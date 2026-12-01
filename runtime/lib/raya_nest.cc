// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-035): the call the AOT front end puts in front of a recognised
// integer loop nest (pkg/vm/lib/transformations/raya_nest.ray). It runs the
// whole nest with a tuned kernel for this CPU (vm/raya_nest_kernels.h) and
// returns true, or returns false having written nothing, and the loops run
// as written.

#include <string.h>

#include <atomic>

#include "vm/bootstrap_natives.h"
#include "vm/flags.h"
#include "vm/native_entry.h"
#include "vm/object.h"
#include "vm/os.h"
#include "vm/raya_nest_kernels.h"

#if defined(__linux__) || defined(__ANDROID__)
#include <sys/auxv.h>
#include <sys/prctl.h>
#endif
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#include <immintrin.h>  // _xgetbv
#include <intrin.h>     // __cpuidex
#endif

namespace dart {

DEFINE_FLAG(bool,
            raya_nest_kernels,
            true,
            "Raya: run the integer loop nests the AOT front end recognised "
            "(matrix products, convolutions, polynomial products) with the "
            "kernel tuned for this CPU. Off: the loops run as written.");
DEFINE_FLAG(bool,
            trace_raya_nest,
            false,
            "Raya: print the kernel each recognised loop nest ran, or why it "
            "ran as written.");
DEFINE_FLAG(int,
            raya_nest_isa,
            -1,
            "Raya: highest loop-nest kernel family to use (tests): 0 none; "
            "arm64 1 dotprod, 2 i8mm, 3 SVE 256-bit; x64 11 AVX-512 VNNI, 12 AMX-INT8.");

DEFINE_FLAG(bool,
            raya_nest_widest,
            false,
            "Raya: use the widest loop-nest kernel of the family at every size "
            "(tests; normally Graviton3 keeps small nests on NEON).");

DEFINE_FLAG(bool,
            raya_nest_codegen,
            true,
            "Raya: let the vector code the AOT compiler emits in place run "
            "byte dot products and polynomial products. Off: they go to the "
            "kernels (or run as written).");
DEFINE_FLAG(int,
            raya_nest_codegen_isa,
            -1,
            "Raya: the compiler's loop-nest code paths allowed (tests), as a "
            "mask of bits: arm64 1 NEON dot product, 2 SVE 256-bit; x64 256 "
            "AVX2, 512 AVX-512 VNNI. -1: all this CPU has.");

static std::atomic<int64_t> raya_nest_runs{0};

// Raya (SP-036): the CPU features the compiler's inline loop-nest code
// (vm/compiler/backend/raya_nest_codegen*.cc) may use. The code tests these
// bits at run time, so one snapshot runs on any CPU of its architecture.
// The bit values are RayaNestCodegen's (raya_nest_codegen.h).
static int64_t RayaNestCodegenCpuBits() {
  int64_t bits = 0;
#if defined(__aarch64__) || defined(_M_ARM64)
#if defined(__linux__) || defined(__ANDROID__)
  const unsigned long hw = getauxval(AT_HWCAP);
  if ((hw & (1ul << 20)) != 0) bits |= 1;  // HWCAP_ASIMDDP
  // SVE with 256-bit vectors (PR_SVE_GET_VL, bytes in the low 16 bits).
  if ((hw & (1ul << 22)) != 0 && (prctl(51, 0, 0, 0, 0) & 0xFFFF) == 32) {
    bits |= 2;
  }
#elif defined(__APPLE__)
  int v = 0;
  size_t len = sizeof(v);
  if (sysctlbyname("hw.optional.arm.FEAT_DotProd", &v, &len, nullptr, 0) ==
          0 &&
      v != 0) {
    bits |= 1;
  }
#elif defined(_WIN32)
  if (IsProcessorFeaturePresent(43)) bits |= 1;  // PF_ARM_V82_DP_...
#endif
#elif defined(__x86_64__) || defined(_M_X64)
  uint32_t r[4] = {0, 0, 0, 0};
  auto cpuid = [&](uint32_t leaf, uint32_t sub) {
#if defined(_WIN32)
    int info[4];
    __cpuidex(info, static_cast<int>(leaf), static_cast<int>(sub));
    for (int i = 0; i < 4; i++) r[i] = static_cast<uint32_t>(info[i]);
#else
    __asm__ volatile("cpuid"
                     : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3])
                     : "a"(leaf), "c"(sub));
#endif
  };
  cpuid(0, 0);
  if (r[0] < 7) return 0;
  cpuid(1, 0);
  const uint32_t ecx1 = r[2];
  if ((ecx1 & (1u << 27)) == 0 || (ecx1 & (1u << 28)) == 0) return 0;
  uint64_t xcr0 = 0;
#if defined(_WIN32)
  xcr0 = _xgetbv(0);
#else
  uint32_t lo = 0, hi = 0;
  __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  xcr0 = (static_cast<uint64_t>(hi) << 32) | lo;
#endif
  if ((xcr0 & 0x6) != 0x6) return 0;  // XMM and YMM state
  cpuid(7, 0);
  const uint32_t ebx7 = r[1], ecx7 = r[2];
  const bool avx2 = (ebx7 & (1u << 5)) != 0;
  const bool bmi2 = (ebx7 & (1u << 8)) != 0;
  if (avx2 && bmi2) bits |= 256;
  // AVX-512 F, BW, VL, VNNI and VBMI (VPERMB), with the opmask and ZMM state.
  const bool zmm = (xcr0 & 0xE0) == 0xE0;
  if (avx2 && bmi2 && zmm && (ebx7 & (1u << 16)) != 0 &&
      (ebx7 & (1u << 30)) != 0 && (ebx7 & (1u << 31)) != 0 &&
      (ecx7 & (1u << 11)) != 0 && (ecx7 & (1u << 1)) != 0) {
    bits |= 512;
  }
#endif
  return bits;
}

static void RayaNestTuning() {
  raya_nest::SetIsaCap(FLAG_raya_nest_isa);
  raya_nest::SetWidest(FLAG_raya_nest_widest);
}

// A typed-data list the kernels can read (and, if `writable`, write).
static bool RayaNestArray(const Object& obj,
                          bool writable,
                          raya_nest::Array* out) {
  const intptr_t cid = obj.GetClassId();
  if (!IsTypedDataBaseClassId(cid)) return false;
  const intptr_t rem = (cid - kFirstTypedDataCid) % kNumTypedDataCidRemainders;
  if (writable && rem == kTypedDataCidRemainderUnmodifiable) return false;
  raya_nest::Elem e;
  switch (cid - rem) {
    case kTypedDataInt8ArrayCid:
      e = raya_nest::kI8;
      break;
    case kTypedDataUint8ArrayCid:
      e = raya_nest::kU8;
      break;
    case kTypedDataUint8ClampedArrayCid:
      if (writable) return false;  // stores clamp
      e = raya_nest::kU8;
      break;
    case kTypedDataInt16ArrayCid:
      e = raya_nest::kI16;
      break;
    case kTypedDataUint16ArrayCid:
      e = raya_nest::kU16;
      break;
    case kTypedDataInt32ArrayCid:
      e = raya_nest::kI32;
      break;
    case kTypedDataUint32ArrayCid:
      e = raya_nest::kU32;
      break;
    case kTypedDataInt64ArrayCid:
      e = raya_nest::kI64;
      break;
    case kTypedDataUint64ArrayCid:
      e = raya_nest::kU64;
      break;
    default:
      return false;
  }
  const TypedDataBase& t = TypedDataBase::Cast(obj);
  out->data = t.DataAddr(0);
  out->length = t.Length();
  out->elem = e;
  return true;
}

// An int argument (Smi or Mint), without a handle: the call is on every
// nest, so it should cost little.
static int64_t RayaNestInt(NativeArguments* arguments, int i) {
  const ObjectPtr p = arguments->NativeArgAt(i);
  if (!p.IsHeapObject()) return Smi::Value(static_cast<SmiPtr>(p));
  return Mint::Value(static_cast<MintPtr>(p));
}

static int64_t WrapAdd(int64_t a, int64_t b) {
  return static_cast<int64_t>(static_cast<uint64_t>(a) +
                              static_cast<uint64_t>(b));
}

static int64_t WrapMul(int64_t a, int64_t b) {
  return static_cast<int64_t>(static_cast<uint64_t>(a) *
                              static_cast<uint64_t>(b));
}

// rayaNestRun(flags, dst, a, b, s0, e0, s1, e1, s2, e2, s3, e3,
//             dst base, dst c0..c3, a base, a c0..c3, b base, b c0..c3)
// flags: bit 0 reduce form, bits 1-3 depth. Loop l runs from s_l to e_l;
// an access's index is base + sum c_l * counter_l.
DEFINE_NATIVE_ENTRY(Internal_rayaNestRun, 0, 27) {
  if (!FLAG_raya_nest_kernels) return Bool::False().ptr();
  const int64_t flags = RayaNestInt(arguments, 0);
  raya_nest::Nest n;
  n.reduce = (flags & 1) != 0;
  n.depth = static_cast<int32_t>((flags >> 1) & 7);
  if (n.depth < 1 || n.depth > raya_nest::kMaxDepth) {
    return Bool::False().ptr();
  }
  const Object& dst = Object::Handle(zone, arguments->NativeArgAt(1));
  const Object& a = Object::Handle(zone, arguments->NativeArgAt(2));
  const Object& b = Object::Handle(zone, arguments->NativeArgAt(3));
  if (!RayaNestArray(dst, /*writable=*/true, &n.dst) ||
      !RayaNestArray(a, /*writable=*/false, &n.a) ||
      !RayaNestArray(b, /*writable=*/false, &n.b)) {
    if (FLAG_trace_raya_nest) {
      OS::PrintErr("raya-nest: as written (not a VM typed-data list)\n");
    }
    return Bool::False().ptr();
  }
  int64_t start[raya_nest::kMaxDepth];
  for (int l = 0; l < raya_nest::kMaxDepth; l++) {
    start[l] = RayaNestInt(arguments, 4 + 2 * l);
    const int64_t end = RayaNestInt(arguments, 5 + 2 * l);
    if (l < n.depth && __builtin_sub_overflow(end, start[l], &n.trip[l])) {
      return Bool::False().ptr();
    }
    if (l >= n.depth) n.trip[l] = 1;
  }
  raya_nest::Array* arrays[3] = {&n.dst, &n.a, &n.b};
  for (int k = 0; k < 3; k++) {
    const int first = 12 + 5 * k;
    int64_t base = RayaNestInt(arguments, first);
    for (int l = 0; l < raya_nest::kMaxDepth; l++) {
      const int64_t c = l < n.depth ? RayaNestInt(arguments, first + 1 + l) : 0;
      arrays[k]->coef[l] = c;
      // Counters from 0: fold the start into the base (wrapping, as the
      // loop's own index arithmetic does).
      base = WrapAdd(base, WrapMul(c, start[l]));
    }
    arrays[k]->base = base;
  }
  RayaNestTuning();
  const char* what = "";
  bool ran;
  {
    NoSafepointScope no_safepoint;
    ran = raya_nest::Run(n, &what);
  }
  if (ran) raya_nest_runs.fetch_add(1, std::memory_order_relaxed);
  if (FLAG_trace_raya_nest) {
    OS::PrintErr("raya-nest: %s %s\n", ran ? "kernel" : "as written", what);
  }
  return Bool::Get(ran).ptr();
}

// rayaNestDot(a, b, s0, e0, a base, a c0, b base, b c0): the sum of the
// products over one loop, or null.
DEFINE_NATIVE_ENTRY(Internal_rayaNestDot, 0, 8) {
  if (!FLAG_raya_nest_kernels) return Object::null();
  raya_nest::Nest n;
  memset(&n, 0, sizeof(n));
  n.depth = 1;
  const Object& a = Object::Handle(zone, arguments->NativeArgAt(0));
  const Object& b = Object::Handle(zone, arguments->NativeArgAt(1));
  if (!RayaNestArray(a, /*writable=*/false, &n.a) ||
      !RayaNestArray(b, /*writable=*/false, &n.b)) {
    return Object::null();
  }
  const int64_t start = RayaNestInt(arguments, 2);
  const int64_t end = RayaNestInt(arguments, 3);
  if (__builtin_sub_overflow(end, start, &n.trip[0])) return Object::null();
  const int64_t ac = RayaNestInt(arguments, 5);
  const int64_t bc = RayaNestInt(arguments, 7);
  n.a.base = WrapAdd(RayaNestInt(arguments, 4), WrapMul(ac, start));
  n.a.coef[0] = ac;
  n.b.base = WrapAdd(RayaNestInt(arguments, 6), WrapMul(bc, start));
  n.b.coef[0] = bc;
  RayaNestTuning();
  const char* what = "";
  int64_t sum = 0;
  bool ran;
  {
    NoSafepointScope no_safepoint;
    ran = raya_nest::RunDot(n, &sum, &what);
  }
  if (FLAG_trace_raya_nest) {
    OS::PrintErr("raya-nest: %s %s\n", ran ? "kernel" : "as written", what);
  }
  if (!ran) return Object::null();
  raya_nest_runs.fetch_add(1, std::memory_order_relaxed);
  return Integer::New(sum);
}

DEFINE_NATIVE_ENTRY(Internal_rayaNestCount, 0, 1) {
  if (RayaNestInt(arguments, 0) == 2) {
    // Raya (SP-036): rayaNestCodegenCpu, read once per isolate group.
    if (!FLAG_raya_nest_codegen) return Smi::New(0);
    int64_t bits = RayaNestCodegenCpuBits();
    if (FLAG_raya_nest_codegen_isa >= 0) bits &= FLAG_raya_nest_codegen_isa;
    return Smi::New(bits);
  }
  if (RayaNestInt(arguments, 0) == 1) {
    if (!FLAG_raya_nest_kernels) return Smi::New(0);
    RayaNestTuning();
    return Smi::New(raya_nest::ActiveIsa());
  }
  return Integer::New(raya_nest_runs.load(std::memory_order_relaxed));
}


// Raya (SP-036): the bodies of rayaNestDotCodegen / rayaNestPolyCodegen, which
// run only where the AOT compiler didn't put its own code in their place:
// "not run", so the kernel call and then the loops do the nest.
DEFINE_NATIVE_ENTRY(Internal_rayaNestDotCodegen, 0, 7) {
  return Integer::New(kMinInt64);
}

DEFINE_NATIVE_ENTRY(Internal_rayaNestPolyCodegen, 0, 10) {
  return Smi::New(0);
}

}  // namespace dart
