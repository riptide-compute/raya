// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-040): RayaVec* on x64. See raya_vec.h.
//
// One RayaVecOp is a register of 16 bytes (XMM: SSE encodings, or VEX when
// the target has AVX2), 32 (YMM: VEX) or 64 (ZMM: EVEX, AVX-512 F + DQ). The
// allocator gives XMM0-14 (XMM15 is FpuTMP), and with AVX-512 XMM16-27 to YMM
// / ZMM values; the AVX-512 sequences use XMM28-31 and k1 / k2 as scratch,
// which nothing else holds. Exactness, as
// raya_vec.h promises it:
//   min / max: MINPD / MAXPD return their second operand when either is NaN
//     or both are zeros, so min is MINPD(a, b) | MINPD(b, a) (bitwise: a
//     NaN stays NaN, -0.0 | 0.0 is -0.0), max is MAXPD(a, b) & MAXPD(b, a)
//     (0.0 for the zeros) with the NaN lanes then set to all ones (a NaN);
//   truncateToInt: CVTTPD2QQ (or CVTTSD2SI per lane) gives
//     0x8000000000000000 for NaN and out-of-range lanes; lanes >= 2^63 become
//     0x7FFF... and NaN lanes 0, as FCVTZS on arm64;
//   int >> k (no VPSRAQ before AVX-512): ((x >>> k) ^ m) - m, m = 1 << (63 - k);
//   int * (no VPMULLQ before AVX-512 DQ): lo*lo + ((lo*hi + hi*lo) << 32)
//     with PMULUDQ, the low 64 bits of the product.
// Code with YMM / ZMM values makes register saves and moves full width and
// emits VZEROUPPER before calls and returns (flow_graph_compiler_x64.cc).

#include "vm/globals.h"  // Needed here to get TARGET_ARCH_X64.
#if defined(TARGET_ARCH_X64)

#include "vm/compiler/assembler/raya_vec_x64_enc.h"
#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/locations.h"
#include "vm/compiler/backend/raya_vec.h"
#include "vm/cpu.h"
#include "vm/flags.h"

#define __ compiler->assembler()->

namespace dart {

DECLARE_FLAG(charp, raya_simd_x64_isa);
DECLARE_FLAG(bool, raya_simd_x64_native);

using namespace raya_x64;  // NOLINT

namespace {

enum class Isa { kSse2, kSse4, kAvx2, kAvx512 };

Isa NativeIsa() {
#if defined(HOST_ARCH_X64) && !defined(DART_INCLUDE_SIMULATOR)
  if (HostCPUFeatures::raya_avx512() && HostCPUFeatures::raya_avx512dq() &&
      HostCPUFeatures::raya_fma()) {
    return Isa::kAvx512;
  }
  if (HostCPUFeatures::raya_avx2() && HostCPUFeatures::raya_fma()) {
    return Isa::kAvx2;
  }
  if (HostCPUFeatures::raya_sse42()) return Isa::kSse4;
#endif
  return Isa::kSse2;
}

Isa TargetIsa() {
  static Isa isa = [] {
    const char* f = FLAG_raya_simd_x64_isa;
    if (FLAG_raya_simd_x64_native || (f != nullptr && strcmp(f, "native") == 0)) {
      return NativeIsa();
    }
    // native:<isa>: this machine's best, at most <isa> (tests use it to
    // cover each level where the machine has it).
    if (f != nullptr && strncmp(f, "native:", 7) == 0) {
      const Isa native = NativeIsa();
      const char* cap = f + 7;
      const Isa limit = strcmp(cap, "sse2") == 0   ? Isa::kSse2
                        : strcmp(cap, "sse4") == 0 ? Isa::kSse4
                        : strcmp(cap, "avx2") == 0 ? Isa::kAvx2
                                                   : Isa::kAvx512;
      return native < limit ? native : limit;
    }
    if (f == nullptr || strcmp(f, "sse2") == 0) return Isa::kSse2;
    if (strcmp(f, "sse4") == 0) return Isa::kSse4;
    if (strcmp(f, "avx2") == 0) return Isa::kAvx2;
    if (strcmp(f, "avx512") == 0) return Isa::kAvx512;
    OS::PrintErr("Raya: unknown --raya-simd-x64-isa=%s (sse2, sse4, avx2, "
                 "avx512 or native); using sse2\n",
                 f);
    return Isa::kSse2;
  }();
  return isa;
}

int L(intptr_t width) {
  return width == 64 ? 2 : width == 32 ? 1 : 0;
}

// The scratch registers of the AVX-512 sequences, which the allocator never
// gives out (it has XMM16-27, see ExtraFpuRegisters).
constexpr int kZ0 = 28, kZ1 = 29, kZ2 = 30, kZ3 = 31;
constexpr int kK1 = 1, kK2 = 2;

class VX {
 public:
  VX(compiler::Assembler* a, intptr_t width)
      : a_(a), isa_(TargetIsa()), width_(width) {}

  bool sse() const { return width_ <= 16 && isa_ < Isa::kAvx2; }
  // AVX-512 targets encode every width with EVEX (registers 16-31 too, and
  // compares into mask registers).
  bool evex() const { return width_ == 64 || isa_ == Isa::kAvx512; }
  bool avx512() const { return isa_ == Isa::kAvx512; }
  intptr_t width() const { return width_; }

  void Put(const Bytes& b) { a_->RayaEmitBytes(b.b, b.n); }

  // A packed op `d = a op b` with map / prefix / opcode, EVEX.W ew.
  // AVX-512 targets use EVEX for any register 16 or above.
  void Op3(OpMap map, OpPp pp, int opcode, int ew, int d, int a, int b,
           int imm = -1, int vw = 0) {
    if (evex() || d >= 16 || a >= 16 || b >= 16) {
      Put(Evex(map, pp, ew, L(width_), opcode, d, a, b, nullptr, imm));
    } else if (!sse()) {
      Put(Vex(map, pp, vw, L(width_), opcode, d, a, b, nullptr, imm));
    } else {
      if (d != a) {
        ASSERT(d != b);
        Movaps(d, a);
      }
      Put(Sse(Prefix(pp), map, false, opcode, d, b, nullptr, imm));
    }
  }
  // A packed op `d = op a` (no vvvv).
  void Op2(OpMap map, OpPp pp, int opcode, int ew, int d, int a, int imm = -1,
           int vw = 0) {
    if (evex() || d >= 16 || a >= 16) {
      Put(Evex(map, pp, ew, L(width_), opcode, d, 0, a, nullptr, imm));
    } else if (!sse()) {
      Put(Vex(map, pp, vw, L(width_), opcode, d, 0, a, nullptr, imm));
    } else {
      Put(Sse(Prefix(pp), map, false, opcode, d, a, nullptr, imm));
    }
  }
  // A shift by an immediate: 66 0F <opcode> /<ext> ib (VEX / EVEX: vvvv is
  // the destination).
  void ShiftImm(int opcode, int ext, int ew, int d, int a, int imm) {
    if (evex() || d >= 16 || a >= 16) {
      Put(Evex(k0F, kPp66, ew, L(width_), opcode, ext, d, a, nullptr, imm));
    } else if (!sse()) {
      Put(Vex(k0F, kPp66, 0, L(width_), opcode, ext, d, a, nullptr, imm));
    } else {
      if (d != a) Movaps(d, a);
      Put(Sse(0x66, k0F, false, opcode, ext, d, nullptr, imm));
    }
  }

  static int Prefix(OpPp pp) {
    return pp == kPp66 ? 0x66 : pp == kPpF3 ? 0xF3 : pp == kPpF2 ? 0xF2 : -1;
  }

  // Register moves of this width.
  void Movaps(int d, int s) {
    if (d == s) return;
    if (evex() || d >= 16 || s >= 16) {
      Put(Evex(k0F, kPp66, 1, L(width_), 0x28, d, 0, s, nullptr));  // VMOVAPD
    } else if (!sse()) {
      Put(Vex(k0F, kPpNone, 0, L(width_), 0x28, d, 0, s, nullptr));
    } else {
      Put(Sse(-1, k0F, false, 0x28, d, s, nullptr));
    }
  }
  void Load(int d, const Mem& m) {  // MOVUPD
    if (evex() || d >= 16) {
      Put(Evex(k0F, kPp66, 1, L(width_), 0x10, d, 0, 0, &m));
    } else if (!sse()) {
      Put(Vex(k0F, kPp66, 0, L(width_), 0x10, d, 0, 0, &m));
    } else {
      Put(Sse(0x66, k0F, false, 0x10, d, 0, &m));
    }
  }
  void Store(const Mem& m, int s) {
    if (evex() || s >= 16) {
      Put(Evex(k0F, kPp66, 1, L(width_), 0x11, s, 0, 0, &m));
    } else if (!sse()) {
      Put(Vex(k0F, kPp66, 0, L(width_), 0x11, s, 0, 0, &m));
    } else {
      Put(Sse(0x66, k0F, false, 0x11, s, 0, &m));
    }
  }

  // Common values.
  void Zero(int d) {
    if (evex() || d >= 16) {
      Put(Evex(k0F, kPp66, 1, L(width_), 0xEF, d, d, d, nullptr));  // VPXORQ
    } else if (!sse()) {
      Put(Vex(k0F, kPp66, 0, L(width_), 0xEF, d, d, d, nullptr));
    } else {
      Put(Sse(0x66, k0F, false, 0xEF, d, d, nullptr));
    }
  }
  void Ones(int d) {
    if (evex() || d >= 16) {
      // VPTERNLOGQ d, d, d, 0xFF.
      Put(Evex(k0F3A, kPp66, 1, L(width_), 0x25, d, d, d, nullptr, 0xFF));
    } else if (!sse()) {
      Put(Vex(k0F, kPp66, 0, L(width_), 0x76, d, d, d, nullptr));  // PCMPEQD
    } else {
      Put(Sse(0x66, k0F, false, 0x76, d, d, nullptr));
    }
  }
  // Every 64-bit lane of d = the GPR r.
  void Broadcast(int d, Register r) {
    if (evex() || d >= 16) {
      // VPBROADCASTQ d, r64.
      Put(Evex(k0F38, kPp66, 1, L(width_), 0x7C, d, 0, r, nullptr));
    } else if (!sse()) {
      Put(Vex(k0F, kPp66, 1, 0, 0x6E, d, 0, r, nullptr));  // VMOVQ d, r
      if (width_ == 32) {
        Put(Vex(k0F38, kPp66, 0, 1, 0x59, d, 0, d, nullptr));  // VPBROADCASTQ
      } else {
        Put(Vex(k0F, kPp66, 0, 0, 0x6C, d, d, d, nullptr));  // VPUNPCKLQDQ
      }
    } else {
      Put(Sse(0x66, k0F, true, 0x6E, d, r, nullptr));       // MOVQ d, r
      Put(Sse(0x66, k0F, false, 0x6C, d, d, nullptr));      // PUNPCKLQDQ
    }
  }
  void Broadcast(int d, Register scratch, int64_t value) {
    a_->LoadImmediate(scratch, compiler::Immediate(value));
    Broadcast(d, scratch);
  }

  // Bitwise ops (width-generic encodings: VPANDQ ... with EVEX).
  void And(int d, int a, int b) { Logic(0xDB, d, a, b); }
  void AndNot(int d, int a, int b) { Logic(0xDF, d, a, b); }  // ~a & b
  void Or(int d, int a, int b) { Logic(0xEB, d, a, b); }
  void Xor(int d, int a, int b) { Logic(0xEF, d, a, b); }
  void Logic(int opcode, int d, int a, int b) {
    Op3(k0F, kPp66, opcode, 1, d, a, b);
  }

  void Packed(int opcode, int d, int a, int b) {  // 66 0F <op>: ADDPD ...
    Op3(k0F, kPp66, opcode, 1, d, a, b);
  }

  compiler::Assembler* a() const { return a_; }

 private:
  compiler::Assembler* a_;
  Isa isa_;
  intptr_t width_;
};

// FpuRegister / Register numbers.
int F(const Location& loc) {
  return static_cast<int>(loc.fpu_reg());
}

}  // namespace

DEFINE_FLAG(bool,
            raya_vec_zmm16,
            true,
            "Raya: AVX-512 code keeps YMM / ZMM values in XMM16-31 too.");

// XMM16-27 (XMM28-31 are the AVX-512 sequences' scratch, kZ0-kZ3).
intptr_t RayaVec::ExtraFpuRegisters() {
  return FLAG_raya_vec_zmm16 && TargetIsa() == Isa::kAvx512 &&
                 CompilerState::Current().raya_fpu_width() > 16
             ? 12
             : 0;
}

intptr_t RayaVec::MaxWidth() {
  switch (TargetIsa()) {
    case Isa::kAvx512:
      return 64;
    case Isa::kAvx2:
      return 32;
    default:
      return 16;
  }
}

bool RayaVec::Supported(RayaVecOpInstr::Op op, intptr_t width) {
  const Isa isa = TargetIsa();
  if (width > MaxWidth()) return false;
  switch (op) {
    case RayaVecOpInstr::kScalarFma:
    case RayaVecOpInstr::kFFma:
    case RayaVecOpInstr::kFNmadd:
    case RayaVecOpInstr::kFMsub:
    case RayaVecOpInstr::kFNmsub:
      return isa >= Isa::kAvx2;
    case RayaVecOpInstr::kFFloor:
    case RayaVecOpInstr::kFCeil:
    case RayaVecOpInstr::kFTrunc:
    case RayaVecOpInstr::kFRint:
    case RayaVecOpInstr::kICmpGt:
      return isa >= Isa::kSse4;
    default:
      return true;
  }
}

bool RayaVec::GatherSupported(intptr_t width) {
  return width <= MaxWidth();
}

// AVX-512: a constant operand is a 64-bit pool entry broadcast to every lane
// ({1to8} / {1to4} / {1to2}), in the position the instruction reads memory.
bool RayaVec::ConstOperandSupported(RayaVecOpInstr::Op op,
                                    intptr_t pos,
                                    intptr_t width) {
  if (TargetIsa() != Isa::kAvx512 || width > MaxWidth()) return false;
  switch (op) {
    case RayaVecOpInstr::kFAdd:
    case RayaVecOpInstr::kFSub:
    case RayaVecOpInstr::kFMul:
    case RayaVecOpInstr::kFDiv:
    case RayaVecOpInstr::kIAdd:
    case RayaVecOpInstr::kISub:
    case RayaVecOpInstr::kIAnd:
    case RayaVecOpInstr::kIOr:
    case RayaVecOpInstr::kIXor:
    case RayaVecOpInstr::kICmpEq:
    case RayaVecOpInstr::kFCmpEq:
    case RayaVecOpInstr::kFCmpNe:
      return pos == 1;
    case RayaVecOpInstr::kFCmpLt:
    case RayaVecOpInstr::kFCmpLe:
      return pos == 0 || pos == 1;  // the other side: the swapped predicate
    case RayaVecOpInstr::kFFma:
    case RayaVecOpInstr::kFNmadd:
    case RayaVecOpInstr::kFMsub:
    case RayaVecOpInstr::kFNmsub:
      return pos == 0 || pos == 2;  // (c, a, b): the addend or a factor
    default:
      return false;
  }
}

// ---------------------------------------------------------------------------
// RayaVecOp.

namespace {

// Temps per op: FPU temps (and whether it needs one GPR).
struct OpNeeds {
  int fpu = 0;
  bool gpr = false;
  bool same_as_first = false;
};

OpNeeds Needs(RayaVecOpInstr::Op op, intptr_t width) {
  VX v(nullptr, width);
  const bool z = v.avx512();  // the ZMM scratch registers
  const bool sse = v.sse();
  OpNeeds n;
  n.same_as_first = sse;
  switch (op) {
    case RayaVecOpInstr::kFNeg:
    case RayaVecOpInstr::kFAbs:
    case RayaVecOpInstr::kINot:
    case RayaVecOpInstr::kINeg:
      n.fpu = z ? 0 : 1;
      break;
    case RayaVecOpInstr::kFMin:
    case RayaVecOpInstr::kFMax:
      n.fpu = z ? 0 : 2;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kFMinLane:
    case RayaVecOpInstr::kFMaxLane:
      n.fpu = z ? 0 : 4;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kFFma:
    case RayaVecOpInstr::kFNmadd:
    case RayaVecOpInstr::kFMsub:
    case RayaVecOpInstr::kFNmsub:
    case RayaVecOpInstr::kScalarFma:
      n.same_as_first = true;  // VFMADD213: d = b * d + c
      break;
    case RayaVecOpInstr::kSelect:
      n.fpu = z ? 0 : 1;
      n.same_as_first = sse || z;  // f's register (VPTERNLOGQ, the XORs)
      break;
    case RayaVecOpInstr::kFToInt:
      n.gpr = true;
      n.fpu = z ? 0 : 1;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kIToFloat:
      n.gpr = true;
      n.fpu = z ? 0 : 1;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kIMul:
      n.fpu = z ? 0 : 2;
      break;
    case RayaVecOpInstr::kISar:
      n.fpu = z ? 0 : 1;
      n.gpr = !z;
      break;
    case RayaVecOpInstr::kICmpEq:
      n.fpu = (sse && v.width() == 16 && TargetIsa() < Isa::kSse4) ? 1 : 0;
      break;
    case RayaVecOpInstr::kFMake:
    case RayaVecOpInstr::kIMake:
      n.fpu = z ? 0 : 1;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kFLane:
    case RayaVecOpInstr::kFSum:
      n.fpu = z ? 0 : 2;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kILane:
      n.fpu = z ? 0 : 1;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kISum:
      n.fpu = z ? 0 : 2;
      n.gpr = true;
      n.same_as_first = false;
      break;
    case RayaVecOpInstr::kFSplat:
    case RayaVecOpInstr::kISplat:
    case RayaVecOpInstr::kZero:
    case RayaVecOpInstr::kSplatConst:
      n.same_as_first = false;
      break;
    default:
      break;
  }
  return n;
}

}  // namespace

LocationSummary* RayaVecOpInstr::MakeLocationSummary(Zone* zone,
                                                     bool opt) const {
  const OpNeeds n = Needs(op(), width());
  const intptr_t inputs = InputCount();
  const intptr_t temps = n.fpu + (n.gpr ? 1 : 0);
  LocationSummary* locs = new (zone)
      LocationSummary(zone, inputs, temps, LocationSummary::kNoCall);
  for (intptr_t i = 0; i < inputs; i++) {
    const Representation rep = RequiredInputRepresentation(i);
    locs->set_in(i, rep == kUnboxedInt64 ? Location::RequiresRegister()
                                         : Location::RequiresFpuRegister());
  }
  for (intptr_t i = 0; i < n.fpu; i++) {
    locs->set_temp(i, Location::RequiresFpuRegister());
  }
  if (n.gpr) locs->set_temp(n.fpu, Location::RequiresRegister());
  const Representation rep = representation();
  if (rep == kUnboxedInt64) {
    locs->set_out(0, Location::RequiresRegister());
  } else if (n.same_as_first && inputs > 0 &&
             RequiredInputRepresentation(0) != kUnboxedInt64) {
    locs->set_out(0, Location::SameAsFirstInput());
  } else {
    locs->set_out(0, Location::RequiresFpuRegister());
  }
  return locs;
}

namespace {

// Lane-wise math.min / math.max (see the file comment). d may be a or b:
// every input is read before d is written. Temps: t0 (and t1 for max) except
// with AVX-512 (kZ0 and k1).
void MinMax(VX* v, bool max, int d, int a, int b, int t0, int t1) {
  const int op = max ? 0x5F : 0x5D;
  if (!v->sse()) {
    const bool z = v->avx512();
    if (z) t0 = kZ0;
    if (max) {
      // The NaN lanes, unordered a, b.
      if (z) {
        v->Put(Evex(k0F, kPp66, 1, L(v->width()), 0xC2, kK1, a, b, nullptr, 3));
      } else {
        v->Op3(k0F, kPp66, 0xC2, 1, t1, a, b, 3);  // VCMPUNORDPD
      }
    }
    v->Packed(op, t0, a, b);
    v->Packed(op, d, b, a);
    if (!max) {
      v->Or(d, d, t0);
      return;
    }
    v->And(d, d, t0);
    if (z) {
      // VPTERNLOGQ d{k1}, d, d, 0xFF: all ones, a NaN.
      v->Put(Evex(k0F3A, kPp66, 1, L(v->width()), 0x25, d, d, d, nullptr, 0xFF,
                  kK1));
    } else {
      v->Or(d, d, t1);
    }
    return;
  }
  // SSE: in the temps, then d.
  v->Movaps(t0, a);
  v->Packed(op, t0, t0, b);  // op(a, b)
  v->Movaps(t1, b);
  v->Packed(op, t1, t1, a);  // op(b, a)
  if (!max) {
    v->Or(t0, t0, t1);
  } else {
    v->And(t0, t0, t1);
    v->Movaps(t1, a);
    v->Op3(k0F, kPp66, 0xC2, 1, t1, t1, b, 3);  // CMPUNORDPD
    v->Or(t0, t0, t1);
  }
  v->Movaps(d, t0);
}

// The upper half of register s (width w) into the low half of d (width w/2):
// VEXTRACTF128 / VEXTRACTF64X4. For w == 16, d's low lane = s's high lane.
void UpperHalf(compiler::Assembler* a, intptr_t w, int d, int s) {
  VX v(a, w);
  if (w == 64) {
    v.Put(Evex(k0F3A, kPp66, 1, 2, 0x1B, s, 0, d, nullptr, 1));
  } else if (w == 32) {
    if (v.evex()) {
      v.Put(Evex(k0F3A, kPp66, 1, 1, 0x19, s, 0, d, nullptr, 1));  // 64x2
    } else {
      v.Put(Vex(k0F3A, kPp66, 0, 1, 0x19, s, 0, d, nullptr, 1));
    }
  } else {
    VX x(a, 16);
    if (x.sse()) {
      x.Movaps(d, s);
      x.Put(Sse(0x66, k0F, false, 0x15, d, d, nullptr));  // UNPCKHPD d, d
    } else {
      x.Op3(k0F, kPp66, 0x15, 1, d, s, s);
    }
  }
}

// Truncation, saturating, NaN -> 0, without AVX-512 DQ: lane by lane through
// a GPR and the stack.
void TruncLanes(compiler::Assembler* assembler, intptr_t w, int d, int s,
                Register r) {
  VX v(assembler, w);
  const int lanes = static_cast<int>(w / 8);
  assembler->subq(RSP, compiler::Immediate(w));
  v.Store(M(RSP), s);
  for (int i = 0; i < lanes; i++) {
    compiler::Label ok;
    // CVTTSD2SI r, [rsp + 8i]
    const Mem m = M(RSP, 8 * i);
    if (v.sse()) {
      v.Put(Sse(0xF2, k0F, true, 0x2C, r, 0, &m));
    } else {
      v.Put(Vex(k0F, kPpF2, 1, 0, 0x2C, r, 0, 0, &m));
    }
    // r == 0x8000000000000000 (NaN or out of range): fix it up.
    assembler->cmpq(r, compiler::Immediate(1));
    assembler->j(NO_OVERFLOW, &ok, compiler::Assembler::kNearJump);
    {
      compiler::Label nan;
      // A NaN compares unordered with itself; a lane >= 2^63 is positive.
      assembler->movsd(FpuTMP, compiler::Address(RSP, 8 * i));
      assembler->comisd(FpuTMP, FpuTMP);
      assembler->j(PARITY_EVEN, &nan, compiler::Assembler::kNearJump);
      assembler->movq(TMP, compiler::Address(RSP, 8 * i));
      assembler->testq(TMP, TMP);
      assembler->j(NEGATIVE, &ok, compiler::Assembler::kNearJump);
      assembler->subq(r, compiler::Immediate(1));  // 0x7FFF...
      assembler->jmp(&ok, compiler::Assembler::kNearJump);
      assembler->Bind(&nan);
      assembler->xorq(r, r);  // NaN -> 0
    }
    assembler->Bind(&ok);
    assembler->movq(compiler::Address(RSP, 8 * i), r);
  }
  v.Load(d, M(RSP));
  assembler->addq(RSP, compiler::Immediate(w));
}

void ConvertLanes(compiler::Assembler* assembler, intptr_t w, int d, int s,
                  Register r) {
  VX v(assembler, w);
  const int lanes = static_cast<int>(w / 8);
  assembler->subq(RSP, compiler::Immediate(w));
  v.Store(M(RSP), s);
  for (int i = 0; i < lanes; i++) {
    assembler->movq(r, compiler::Address(RSP, 8 * i));
    // CVTSI2SD FpuTMP, r (after a XORPS against the false dependency).
    assembler->xorps(FpuTMP, FpuTMP);
    if (v.sse()) {
      v.Put(Sse(0xF2, k0F, true, 0x2A, FpuTMP, r, nullptr));
    } else {
      v.Put(Vex(k0F, kPpF2, 1, 0, 0x2A, FpuTMP, FpuTMP, r, nullptr));
    }
    assembler->movsd(compiler::Address(RSP, 8 * i), FpuTMP);
  }
  v.Load(d, M(RSP));
  assembler->addq(RSP, compiler::Immediate(w));
}

}  // namespace

namespace {

// [PP + offset] of a 64-bit pool entry.
Mem PoolConst(FlowGraphCompiler* compiler, int64_t bits) {
  const intptr_t index =
      compiler->assembler()->object_pool_builder().FindImmediate64(bits);
  return M(PP, static_cast<int32_t>(
                   compiler::target::ObjectPool::element_offset(index) -
                   kHeapObjectTag));
}

// MOVQ r, xmm: VEX / EVEX where the target has AVX (a legacy SSE instruction
// costs an assist in code with YMM / ZMM values), EVEX for XMM16-31.
void MovqOut(compiler::Assembler* a, Register r, int x) {
  VX v(a, 16);
  if (v.evex()) {
    v.Put(Evex(k0F, kPp66, 1, 0, 0x7E, x, 0, r, nullptr));
  } else if (!v.sse()) {
    v.Put(Vex(k0F, kPp66, 1, 0, 0x7E, x, 0, r, nullptr));
  } else {
    a->movq(r, static_cast<XmmRegister>(x));
  }
}

// The FMA opcodes (66 0F38, W1): 213 (d = b * d + c, the 132 opcode - 0x10)
// and 231 (d = a * b + d, + 0x10).
int FmaOpcode(RayaVecOpInstr::Op op, bool form231) {
  int base;
  switch (op) {
    case RayaVecOpInstr::kFFma:
      base = 0xA8;
      break;
    case RayaVecOpInstr::kFMsub:
      base = 0xAA;
      break;
    case RayaVecOpInstr::kFNmadd:
      base = 0xAC;
      break;
    case RayaVecOpInstr::kFNmsub:
      base = 0xAE;
      break;
    default:
      UNREACHABLE();
      return 0;
  }
  return form231 ? base + 0x10 : base;
}

// An op whose operand cpos() is the constant imm() (AVX-512, EVEX with an
// embedded broadcast).
void EmitWithConstant(FlowGraphCompiler* compiler, RayaVecOpInstr* instr) {
  using O = RayaVecOpInstr;
  LocationSummary* locs = instr->locs();
  const intptr_t w = instr->width();
  const int ll = L(w);
  const Mem m = PoolConst(compiler, instr->imm());
  auto in = [&](intptr_t i) { return F(locs->in(i)); };
  const int d = F(locs->out(0));
  VX v(compiler->assembler(), w);
  auto bin = [&](OpMap map, int opcode) {
    v.Put(Evex(map, kPp66, 1, ll, opcode, d, in(0), 0, &m, -1, 0, false, true));
  };
  switch (instr->op()) {
    case O::kFAdd:
      bin(k0F, 0x58);
      break;
    case O::kFSub:
      bin(k0F, 0x5C);
      break;
    case O::kFMul:
      bin(k0F, 0x59);
      break;
    case O::kFDiv:
      bin(k0F, 0x5E);
      break;
    case O::kIAdd:
      bin(k0F, 0xD4);
      break;
    case O::kISub:
      bin(k0F, 0xFB);
      break;
    case O::kIAnd:
      bin(k0F, 0xDB);
      break;
    case O::kIOr:
      bin(k0F, 0xEB);
      break;
    case O::kIXor:
      bin(k0F, 0xEF);
      break;
    case O::kICmpEq:
      v.Put(Evex(k0F38, kPp66, 1, ll, 0x29, kK1, in(0), 0, &m, -1, 0, false,
                 true));
      v.Put(Evex(k0F38, kPpF3, 1, ll, 0x38, d, 0, kK1, nullptr));  // VPMOVM2Q
      break;
    case O::kFCmpEq:
    case O::kFCmpNe:
    case O::kFCmpLt:
    case O::kFCmpLe: {
      int pred = instr->op() == O::kFCmpEq   ? 0x00
                 : instr->op() == O::kFCmpNe ? 0x04
                 : instr->op() == O::kFCmpLt ? 0x11
                                             : 0x12;
      if (instr->cpos() == 0) {
        // c < a is a > c (GT_OQ), c <= a is a >= c (GE_OQ).
        if (instr->op() == O::kFCmpLt) pred = 0x1E;
        if (instr->op() == O::kFCmpLe) pred = 0x1D;
      }
      v.Put(Evex(k0F, kPp66, 1, ll, 0xC2, kK1, in(0), 0, &m, pred, 0, false,
                 true));
      v.Put(Evex(k0F38, kPpF3, 1, ll, 0x38, d, 0, kK1, nullptr));
      break;
    }
    case O::kFFma:
    case O::kFNmadd:
    case O::kFMsub:
    case O::kFNmsub: {
      // Inputs (c, a, b), d the first one left. Constant b (2): 231,
      // d (= c) = a * [b] + d. Constant c (0): 213, d (= a) = b * d + [c].
      ASSERT(d == in(0));
      const bool form231 = instr->cpos() == 2;
      v.Put(Evex(k0F38, kPp66, 1, ll, FmaOpcode(instr->op(), form231), d,
                 in(1), 0, &m, -1, 0, false, true));
      break;
    }
    default:
      UNREACHABLE();
  }
}

}  // namespace

void RayaVecOpInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  LocationSummary* locs = this->locs();
  if (cpos() >= 0) {
    EmitWithConstant(compiler, this);
    return;
  }
  const intptr_t w = width();
  VX v(compiler->assembler(), w);
  const OpNeeds n = Needs(op(), w);
  auto in = [&](intptr_t i) { return F(locs->in(i)); };
  auto temp = [&](intptr_t i) { return F(locs->temp(i)); };
  const Register gpr = n.gpr ? locs->temp(n.fpu).reg() : kNoRegister;
  const bool z = v.avx512();

  if (op() == kScalarFma) {
    // VFMADD213SD d, b, c: d = b * d + c (d is a).
    const int d = F(locs->out(0));
    ASSERT(d == in(0));
    v.Put(Vex(k0F38, kPp66, 1, 0, 0xA9, d, in(1), in(2), nullptr));
    return;
  }

  switch (op()) {
    case kFLane: {
      const int d = F(locs->out(0)), a = in(0);
      intptr_t lane = imm();
      int src = a;
      intptr_t sw = w;
      // Narrow to the 16 bytes holding the lane.
      while (sw > 16) {
        const intptr_t half = sw / 2;
        if (lane >= half / 8) {
          const int t = z ? kZ0 : temp(0);
          UpperHalf(compiler->assembler(), sw, t, src);
          src = t;
          lane -= half / 8;
        }
        sw = half;
      }
      VX x(compiler->assembler(), 16);
      if (lane == 0) {
        x.Movaps(d, src);
      } else {
        UpperHalf(compiler->assembler(), 16, d, src);
      }
      return;
    }
    case kILane: {
      const Register out = locs->out(0).reg();
      intptr_t lane = imm();
      int src = in(0);
      intptr_t sw = w;
      while (sw > 16) {
        const intptr_t half = sw / 2;
        if (lane >= half / 8) {
          const int t = z ? kZ0 : temp(0);
          UpperHalf(compiler->assembler(), sw, t, src);
          src = t;
          lane -= half / 8;
        }
        sw = half;
      }
      if (lane == 1) {
        const int t = z ? kZ1 : temp(0);
        UpperHalf(compiler->assembler(), 16, t, src);
        src = t;
      }
      MovqOut(compiler->assembler(), out, src);
      return;
    }
    case kFSum:
    case kFMinLane:
    case kFMaxLane:
    case kISum: {
      // The halving tree within the register: the upper half into A, then
      // B = cur op A, down to 16 bytes; then lane 0 op lane 1.
      const bool is_int = op() == kISum;
      const bool is_sum = op() == kFSum;
      const bool is_max = op() == kFMaxLane;
      const int A = z ? kZ2 : temp(0);
      const int B = z ? kZ3 : temp(1);
      const int t0 = z ? kZ0 : (n.fpu > 2 ? temp(2) : -1);
      const int t1 = z ? kZ1 : (n.fpu > 3 ? temp(3) : -1);
      int cur = in(0);
      intptr_t sw = w;
      while (sw > 16) {
        const intptr_t half = sw / 2;
        UpperHalf(compiler->assembler(), sw, A, cur);
        VX h(compiler->assembler(), half);
        if (is_sum) {
          h.Packed(0x58, B, cur, A);
        } else if (is_int) {
          h.Op3(k0F, kPp66, 0xD4, 1, B, cur, A);
        } else {
          MinMax(&h, is_max, B, cur, A, t0, t1);
        }
        cur = B;
        sw = half;
      }
      VX x(compiler->assembler(), 16);
      UpperHalf(compiler->assembler(), 16, A, cur);  // A.lane0 = cur.lane1
      if (is_int) {
        const Register out = locs->out(0).reg();
        for (int i = 0; i < 2; i++) {
          MovqOut(compiler->assembler(), i == 0 ? out : gpr, i == 0 ? cur : A);
        }
        __ addq(out, gpr);
        return;
      }
      const int d = F(locs->out(0));
      if (is_sum) {
        // d = cur + A in lane 0 (ADDSD).
        if (z) {
          x.Put(Evex(k0F, kPpF2, 1, 0, 0x58, d, cur, A, nullptr));  // VADDSD
        } else if (!x.sse()) {
          x.Put(Vex(k0F, kPpF2, 0, 0, 0x58, d, cur, A, nullptr));
        } else {
          x.Movaps(d, cur);
          x.Put(Sse(0xF2, k0F, false, 0x58, d, A, nullptr));
        }
      } else {
        MinMax(&x, is_max, d, cur, A, t0, t1);
      }
      return;
    }
    default:
      break;
  }

  const int d = locs->out(0).IsFpuRegister() ? F(locs->out(0)) : -1;
  switch (op()) {
    case kFAdd:
      v.Packed(0x58, d, in(0), in(1));
      break;
    case kFSub:
      v.Packed(0x5C, d, in(0), in(1));
      break;
    case kFMul:
      v.Packed(0x59, d, in(0), in(1));
      break;
    case kFDiv:
      v.Packed(0x5E, d, in(0), in(1));
      break;
    case kFMin:
    case kFMax:
      MinMax(&v, op() == kFMax, d, in(0), in(1), z ? -1 : temp(0),
             z ? -1 : temp(1));
      break;
    case kFNeg:
    case kFAbs: {
      if (z) {
        // VPXORQ / VPANDQ d, a, [mask]{1to8}.
        const Mem m = PoolConst(compiler, op() == kFNeg
                                              ? static_cast<int64_t>(
                                                    uint64_t{1} << 63)
                                              : static_cast<int64_t>(
                                                    ~(uint64_t{1} << 63)));
        v.Put(Evex(k0F, kPp66, 1, L(w), op() == kFNeg ? 0xEF : 0xDB, d, in(0),
                   0, &m, -1, 0, false, true));
        break;
      }
      const int t = temp(0);
      v.Ones(t);
      if (op() == kFNeg) {
        v.ShiftImm(0x73, 6, 1, t, t, 63);  // PSLLQ: the sign bit
        v.Xor(d, in(0), t);
      } else {
        v.ShiftImm(0x73, 2, 1, t, t, 1);  // PSRLQ: all but the sign bit
        v.And(d, in(0), t);
      }
      break;
    }
    case kFSqrt:
      v.Op2(k0F, kPp66, 0x51, 1, d, in(0));
      break;
    case kFFloor:
    case kFCeil:
    case kFTrunc:
    case kFRint: {
      const int mode = op() == kFFloor  ? 0x09
                       : op() == kFCeil ? 0x0A
                       : op() == kFTrunc ? 0x0B
                                         : 0x08;
      // ROUNDPD / VROUNDPD / VRNDSCALEPD (66 0F3A 09 ib; W1 for EVEX).
      v.Op2(k0F3A, kPp66, 0x09, 1, d, in(0), mode);
      break;
    }
    case kFFma:
    case kFNmadd:
    case kFMsub:
    case kFNmsub:
      // VFMADD231PD (VFNMADD / VFMSUB / VFNMSUB) d, a, b: d = a * b + d, d
      // is c (inputs (c, a, b)).
      ASSERT(d == in(0));
      if (v.evex()) {
        v.Put(Evex(k0F38, kPp66, 1, L(w), FmaOpcode(op(), true), d, in(1),
                   in(2), nullptr));
      } else {
        v.Put(Vex(k0F38, kPp66, 1, L(w), FmaOpcode(op(), true), d, in(1),
                  in(2), nullptr));
      }
      break;
    case kFCmpEq:
    case kFCmpNe:
    case kFCmpLt:
    case kFCmpLe: {
      const int pred = op() == kFCmpEq   ? 0x00   // EQ_OQ
                       : op() == kFCmpNe ? 0x04   // NEQ_UQ
                       : op() == kFCmpLt ? 0x11   // LT_OQ
                                         : 0x12;  // LE_OQ
      if (v.evex()) {
        v.Put(Evex(k0F, kPp66, 1, L(w), 0xC2, kK1, in(0), in(1), nullptr,
                   pred));
        v.Put(Evex(k0F38, kPpF3, 1, L(w), 0x38, d, 0, kK1, nullptr));  // VPMOVM2Q
      } else {
        // SSE has only the predicates 0-7; LT_OS / LE_OS (1, 2) are the same
        // comparison (exceptions are masked).
        v.Op3(k0F, kPp66, 0xC2, 1, d, in(0), in(1),
              v.sse() ? (pred & 7) : pred);
      }
      break;
    }
    case kFToInt: {
      if (z) {
        // VCVTTPD2QQ, then lanes >= 2^63 -> 0x7FFF..., NaN -> 0.
        v.Put(Evex(k0F, kPp66, 1, L(w), 0x7A, d, 0, in(0), nullptr));
        v.Broadcast(kZ0, gpr, 0x43E0000000000000);  // 2^63
        v.Put(Evex(k0F, kPp66, 1, L(w), 0xC2, kK1, in(0), kZ0, nullptr,
                   0x1D));                                     // GE_OQ
        v.Ones(kZ1);
        // VPSRLQ d{k1}, z1, 1.
        v.Put(Evex(k0F, kPp66, 1, L(w), 0x73, 2, d, kZ1, nullptr, 1, kK1));
        v.Put(Evex(k0F, kPp66, 1, L(w), 0xC2, kK2, in(0), in(0), nullptr,
                   0x03));  // UNORD_Q
        // VPXORQ d{k2}, d, d.
        v.Put(Evex(k0F, kPp66, 1, L(w), 0xEF, d, d, d, nullptr, -1, kK2));
      } else {
        TruncLanes(compiler->assembler(), w, d, in(0), gpr);
      }
      break;
    }
    case kIToFloat:
      if (z) {
        v.Put(Evex(k0F, kPpF3, 1, L(w), 0xE6, d, 0, in(0), nullptr));  // CVTQQ2PD
      } else {
        ConvertLanes(compiler->assembler(), w, d, in(0), gpr);
      }
      break;
    case kIAdd:
      v.Op3(k0F, kPp66, 0xD4, 1, d, in(0), in(1));
      break;
    case kISub:
      v.Op3(k0F, kPp66, 0xFB, 1, d, in(0), in(1));
      break;
    case kIAnd:
      v.And(d, in(0), in(1));
      break;
    case kIOr:
      v.Or(d, in(0), in(1));
      break;
    case kIXor:
      v.Xor(d, in(0), in(1));
      break;
    case kINot:
      if (z) {
        // VPTERNLOGQ d, a, a, 0x33 (not B).
        v.Put(Evex(k0F3A, kPp66, 1, L(w), 0x25, d, in(0), in(0), nullptr,
                   0x33));
      } else {
        v.Ones(temp(0));
        v.Xor(d, in(0), temp(0));
      }
      break;
    case kINeg: {
      const int t = z ? kZ0 : temp(0);
      v.Zero(t);
      if (v.sse()) {
        // d == a.
        v.Op3(k0F, kPp66, 0xFB, 1, t, t, in(0));
        v.Movaps(d, t);
      } else {
        v.Op3(k0F, kPp66, 0xFB, 1, d, t, in(0));
      }
      break;
    }
    case kIMul:
      if (z) {
        // VPMULLQ (AVX-512 DQ).
        v.Put(Evex(k0F38, kPp66, 1, L(w), 0x40, d, in(0), in(1), nullptr));
      } else {
        const int a = in(0), b = in(1), t1 = temp(0), t2 = temp(1);
        v.ShiftImm(0x73, 2, 1, t1, a, 32);         // hi(a)
        v.Op3(k0F, kPp66, 0xF4, 1, t1, t1, b);     // hi(a) * lo(b)
        v.ShiftImm(0x73, 2, 1, t2, b, 32);         // hi(b)
        v.Op3(k0F, kPp66, 0xF4, 1, t2, t2, a);     // hi(b) * lo(a)
        v.Op3(k0F, kPp66, 0xD4, 1, t1, t1, t2);
        v.ShiftImm(0x73, 6, 1, t1, t1, 32);
        v.Op3(k0F, kPp66, 0xF4, 1, d, a, b);       // lo(a) * lo(b)
        v.Op3(k0F, kPp66, 0xD4, 1, d, d, t1);
      }
      break;
    case kIShl:
      if (imm() == 0) {
        v.Movaps(d, in(0));
      } else {
        v.ShiftImm(0x73, 6, 1, d, in(0), static_cast<int>(imm()));
      }
      break;
    case kIShr:
      if (imm() == 0) {
        v.Movaps(d, in(0));
      } else {
        v.ShiftImm(0x73, 2, 1, d, in(0), static_cast<int>(imm()));
      }
      break;
    case kISar: {
      const int k = static_cast<int>(imm());
      if (k == 0) {
        v.Movaps(d, in(0));
      } else if (z) {
        // VPSRAQ d, a, k: EVEX.66.0F.W1 72 /4 ib.
        v.Put(Evex(k0F, kPp66, 1, L(w), 0x72, 4, d, in(0), nullptr, k));
      } else {
        const int t = temp(0);
        v.ShiftImm(0x73, 2, 1, d, in(0), k);
        v.Broadcast(t, gpr, static_cast<int64_t>(uint64_t{1} << (63 - k)));
        v.Xor(d, d, t);
        v.Op3(k0F, kPp66, 0xFB, 1, d, d, t);  // PSUBQ
      }
      break;
    }
    case kICmpEq:
      if (v.evex()) {
        v.Put(Evex(k0F38, kPp66, 1, L(w), 0x29, kK1, in(0), in(1), nullptr));
        v.Put(Evex(k0F38, kPpF3, 1, L(w), 0x38, d, 0, kK1, nullptr));
      } else if (v.sse() && TargetIsa() < Isa::kSse4) {
        // PCMPEQD, then both halves of each qword: & its dword-swapped self.
        const int t = temp(0);
        v.Op3(k0F, kPp66, 0x76, 0, d, in(0), in(1));
        v.Op2(k0F, kPp66, 0x70, 0, t, d, 0xB1);  // PSHUFD t, d, 0xB1
        v.And(d, d, t);
      } else {
        v.Op3(k0F38, kPp66, 0x29, 1, d, in(0), in(1));  // PCMPEQQ
      }
      break;
    case kICmpGt:
      if (v.evex()) {
        v.Put(Evex(k0F38, kPp66, 1, L(w), 0x37, kK1, in(0), in(1), nullptr));
        v.Put(Evex(k0F38, kPpF3, 1, L(w), 0x38, d, 0, kK1, nullptr));
      } else {
        v.Op3(k0F38, kPp66, 0x37, 1, d, in(0), in(1));  // PCMPGTQ
      }
      break;
    case kSelect: {
      // Inputs (f, t, mask): t where the mask's bits are set, else f.
      const int f = in(0), t = in(1), m = in(2);
      if (z) {
        // VPTERNLOGQ d (= f), t, m: m ? t : f, table 0xD8 (A f, B t, C m).
        ASSERT(d == f);
        v.Put(Evex(k0F3A, kPp66, 1, L(w), 0x25, d, t, m, nullptr, 0xD8));
      } else if (v.sse()) {
        // d is f: d = (d & ~m) | (t & m) = ((t ^ d) & m) ^ d.
        ASSERT(d == f);
        const int u = temp(0);
        v.Movaps(u, t);
        v.Xor(u, u, d);
        v.And(u, u, m);
        v.Xor(d, d, u);
      } else {
        const int u = temp(0);
        v.Xor(u, t, f);
        v.And(u, u, m);
        v.Xor(d, f, u);
      }
      break;
    }
    case kFSplat: {
      const int s = in(0);
      if (v.evex() && w >= 32) {
        v.Put(Evex(k0F38, kPp66, 1, L(w), 0x19, d, 0, s, nullptr));  // VBROADCASTSD
      } else if (v.evex()) {
        v.Put(Evex(k0F, kPpF2, 1, 0, 0x12, d, 0, s, nullptr));  // VMOVDDUP
      } else if (w == 32) {
        v.Put(Vex(k0F38, kPp66, 0, 1, 0x19, d, 0, s, nullptr));
      } else if (v.sse()) {
        v.Movaps(d, s);
        v.Put(Sse(0x66, k0F, false, 0x14, d, d, nullptr));  // UNPCKLPD d, d
      } else {
        v.Put(Vex(k0F, kPpF2, 0, 0, 0x12, d, 0, s, nullptr));  // VMOVDDUP
      }
      break;
    }
    case kISplat:
      v.Broadcast(d, locs->in(0).reg());
      break;
    case kZero:
      v.Zero(d);
      break;
    case kSplatConst: {
      // From the object pool: VBROADCASTSD / VPBROADCASTQ / VMOVDDUP m64.
      const intptr_t index =
          compiler->assembler()->object_pool_builder().FindImmediate64(imm());
      const Mem m =
          M(PP, static_cast<int32_t>(
                    compiler::target::ObjectPool::element_offset(index) -
                    kHeapObjectTag));
      if (imm() == 0) {
        v.Zero(d);
      } else if (v.evex() && w >= 32) {
        v.Put(Evex(k0F38, kPp66, 1, L(w), 0x19, d, 0, 0, &m));  // VBROADCASTSD
      } else if (v.evex()) {
        v.Put(Evex(k0F, kPpF2, 1, 0, 0x12, d, 0, 0, &m));  // VMOVDDUP
      } else if (w == 32) {
        v.Put(Vex(k0F38, kPp66, 0, 1, 0x19, d, 0, 0, &m));
      } else if (v.sse()) {
        // MOVSD d, m64 (the upper lane zeroed), UNPCKLPD d, d.
        v.Put(Sse(0xF2, k0F, false, 0x10, d, 0, &m));
        v.Put(Sse(0x66, k0F, false, 0x14, d, d, nullptr));
      } else {
        v.Put(Vex(k0F, kPpF2, 0, 0, 0x12, d, 0, 0, &m));  // VMOVDDUP
      }
      break;
    }
    case kFMake:
    case kIMake: {
      // Pairs into 16-byte registers, then halves into the wider ones.
      const intptr_t lanes = w / 8;
      const bool is_int = op() == kIMake;
      VX x(compiler->assembler(), 16);
      auto pair = [&](int dst, intptr_t i) {
        if (is_int) {
          const Register r0 = locs->in(i).reg(), r1 = locs->in(i + 1).reg();
          if (x.evex()) {
            x.Put(Evex(k0F, kPp66, 1, 0, 0x6E, dst, 0, r0, nullptr));
            x.Put(Evex(k0F3A, kPp66, 1, 0, 0x22, dst, dst, r1, nullptr, 1));
          } else if (x.sse()) {
            x.Put(Sse(0x66, k0F, true, 0x6E, dst, r0, nullptr));     // MOVQ
            x.Put(Sse(0x66, k0F, true, 0x6E, FpuTMP, r1, nullptr));
            x.Put(Sse(0x66, k0F, false, 0x6C, dst, FpuTMP, nullptr));  // PUNPCKLQDQ
          } else {
            x.Put(Vex(k0F, kPp66, 1, 0, 0x6E, dst, 0, r0, nullptr));
            x.Put(Vex(k0F3A, kPp66, 1, 0, 0x22, dst, dst, r1, nullptr, 1));
          }
        } else {
          const int s0 = in(i), s1 = in(i + 1);
          if (x.sse()) {
            if (dst == s1) {
              x.Movaps(FpuTMP, s1);
              x.Movaps(dst, s0);
              x.Put(Sse(0x66, k0F, false, 0x14, dst, FpuTMP, nullptr));
            } else {
              x.Movaps(dst, s0);
              x.Put(Sse(0x66, k0F, false, 0x14, dst, s1, nullptr));
            }
          } else {
            x.Op3(k0F, kPp66, 0x14, 1, dst, s0, s1);  // VUNPCKLPD
          }
        }
      };
      if (lanes == 2) {
        pair(d, 0);
      } else if (lanes == 4) {
        const int t = z ? kZ0 : temp(0);
        pair(t, 2);
        pair(d, 0);
        // VINSERTF128 d, d, t, 1 (or the EVEX VINSERTF64X2).
        if (v.evex()) {
          v.Put(Evex(k0F3A, kPp66, 1, 1, 0x18, d, d, t, nullptr, 1));
        } else {
          v.Put(Vex(k0F3A, kPp66, 0, 1, 0x18, d, d, t, nullptr, 1));
        }
      } else {
        // 8 lanes, AVX-512: four pairs, two YMM, one ZMM.
        pair(kZ0, 0);
        pair(kZ1, 2);
        pair(kZ2, 4);
        pair(kZ3, 6);
        v.Put(Evex(k0F3A, kPp66, 1, 1, 0x18, kZ0, kZ0, kZ1, nullptr, 1));
        v.Put(Evex(k0F3A, kPp66, 1, 1, 0x18, kZ2, kZ2, kZ3, nullptr, 1));
        // VINSERTF64X4 d, z0, z2, 1.
        v.Put(Evex(k0F3A, kPp66, 1, 2, 0x1A, d, kZ0, kZ2, nullptr, 1));
      }
      break;
    }
    default:
      UNREACHABLE();
  }
}

// ---------------------------------------------------------------------------
// Unbox / Box / Load / Store / Gather.

LocationSummary* RayaVecUnboxInstr::MakeLocationSummary(Zone* zone,
                                                        bool opt) const {
  LocationSummary* locs =
      new (zone) LocationSummary(zone, 1, 0, LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecUnboxInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  VX v(compiler->assembler(), width());
  const Register obj = locs()->in(0).reg();
  v.Load(F(locs()->out(0)),
         M(obj, static_cast<int32_t>(offset() - kHeapObjectTag)));
}

LocationSummary* RayaVecBoxInstr::MakeLocationSummary(Zone* zone,
                                                      bool opt) const {
  const intptr_t n = InputCount();
  LocationSummary* locs = new (zone)
      LocationSummary(zone, n, 1, LocationSummary::kCallOnSlowPath);
  for (intptr_t i = 0; i < n; i++) {
    locs->set_in(i, Location::RequiresFpuRegister());
  }
  locs->set_temp(0, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresRegister());
  return locs;
}

void RayaVecBoxInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register out = locs()->out(0).reg();
  const Register temp = locs()->temp(0).reg();
  BoxAllocationSlowPath::Allocate(compiler, this, cls(), out, temp);
  // The words after the lanes (alignment padding) must be valid for the GC:
  // the inline allocation doesn't initialize them.
  for (intptr_t off = offset() + InputCount() * width();
       off < static_cast<intptr_t>(
                 compiler::target::Class::GetInstanceSize(cls()));
       off += compiler::target::kWordSize) {
    __ movq(compiler::FieldAddress(out, off), compiler::Immediate(0));
  }
  VX v(compiler->assembler(), width());
  for (intptr_t i = 0; i < InputCount(); i++) {
    v.Store(M(out, static_cast<int32_t>(offset() + i * width() -
                                        kHeapObjectTag)),
            F(locs()->in(i)));
  }
}

// (Loads and stores use a temp, not TMP, which may hold the wide spill base.)
LocationSummary* RayaVecLoadInstr::MakeLocationSummary(Zone* zone,
                                                       bool opt) const {
  LocationSummary* locs =
      new (zone) LocationSummary(zone, 2, 1, LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_temp(0, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecLoadInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register array = locs()->in(0).reg();
  const Register index = locs()->in(1).reg();
  const Register data = locs()->temp(0).reg();
  __ movq(data, compiler::FieldAddress(
                    array, compiler::target::PointerBase::data_offset()));
  VX v(compiler->assembler(), width());
  v.Load(F(locs()->out(0)),
         MI(data, index, 3, static_cast<int32_t>(8 * lane_offset())));
}

LocationSummary* RayaVecStoreInstr::MakeLocationSummary(Zone* zone,
                                                        bool opt) const {
  LocationSummary* locs =
      new (zone) LocationSummary(zone, 3, 1, LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_in(2, Location::RequiresFpuRegister());
  locs->set_temp(0, Location::RequiresRegister());
  return locs;
}

void RayaVecStoreInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register array = locs()->in(0).reg();
  const Register index = locs()->in(1).reg();
  const Register data = locs()->temp(0).reg();
  __ movq(data, compiler::FieldAddress(
                    array, compiler::target::PointerBase::data_offset()));
  VX v(compiler->assembler(), width());
  v.Store(MI(data, index, 3, static_cast<int32_t>(8 * lane_offset())),
          F(locs()->in(2)));
}

namespace {

// Throws the RangeError of a gather: the first lane (from lane 0) that is
// not an index of the table, through the Thread slots, as RangeErrorSlowPath
// does for an unboxed GenericCheckBound.
class RayaGatherErrorSlowPath : public ThrowErrorSlowPathCode {
 public:
  RayaGatherErrorSlowPath(RayaVecGatherInstr* instr,
                          Register length,
                          Register index,
                          int lanes_reg,
                          intptr_t width)
      : ThrowErrorSlowPathCode(instr, kRangeErrorUnboxedInt64RuntimeEntry),
        length_(length),
        index_(index),
        lanes_reg_(lanes_reg),
        width_(width) {}
  virtual const char* name() { return "raya gather"; }
  virtual intptr_t GetNumberOfArgumentsForRuntimeCall() { return 0; }

  virtual void EmitCodeAtSlowPathEntry(FlowGraphCompiler* compiler) {
    // The lanes (index + offset) are in lanes_reg_ still: find the first one
    // with lane >= length (unsigned).
    compiler::Label found;
    __ subq(RSP, compiler::Immediate(width_));
    VX v(compiler->assembler(), width_);
    v.Store(M(RSP), lanes_reg_);
    for (intptr_t i = 0; i < width_ / 8; i++) {
      __ movq(index_, compiler::Address(RSP, 8 * i));
      __ cmpq(index_, length_);
      __ j(ABOVE_EQUAL, &found);
    }
    __ Bind(&found);
    __ addq(RSP, compiler::Immediate(width_));
  }

  virtual void PushArgumentsForRuntimeCall(FlowGraphCompiler* compiler) {
    __ StoreToOffset(length_, THR,
                     compiler::target::Thread::unboxed_runtime_arg_offset());
    __ StoreToOffset(
        index_, THR,
        compiler::target::Thread::unboxed_runtime_arg_offset() + kInt64Size);
  }

 private:
  const Register length_;
  const Register index_;
  const int lanes_reg_;
  const intptr_t width_;
};

}  // namespace

namespace {

// The RangeError of a RayaVecCheck: index (or the last lane's, index + n - 1,
// when index itself is in range).
class RayaCheckErrorSlowPath : public ThrowErrorSlowPathCode {
 public:
  RayaCheckErrorSlowPath(RayaVecCheckInstr* instr,
                         Register length,
                         Register index,
                         Register report)
      : ThrowErrorSlowPathCode(instr, kRangeErrorUnboxedInt64RuntimeEntry),
        length_(length),
        index_(index),
        report_(report),
        n_(instr->n()) {}
  virtual const char* name() { return "raya check"; }
  virtual intptr_t GetNumberOfArgumentsForRuntimeCall() { return 0; }
  virtual void EmitCodeAtSlowPathEntry(FlowGraphCompiler* compiler) {
    compiler::Label done;
    __ movq(report_, index_);
    __ cmpq(index_, length_);
    __ j(ABOVE_EQUAL, &done, compiler::Assembler::kNearJump);
    __ addq(report_, compiler::Immediate(n_ - 1));
    __ Bind(&done);
  }
  virtual void PushArgumentsForRuntimeCall(FlowGraphCompiler* compiler) {
    __ StoreToOffset(length_, THR,
                     compiler::target::Thread::unboxed_runtime_arg_offset());
    __ StoreToOffset(
        report_, THR,
        compiler::target::Thread::unboxed_runtime_arg_offset() + kInt64Size);
  }

 private:
  const Register length_, index_, report_;
  const intptr_t n_;
};

}  // namespace

LocationSummary* RayaVecCheckInstr::MakeLocationSummary(Zone* zone,
                                                        bool opt) const {
  LocationSummary* locs = new (zone)
      LocationSummary(zone, 2, 2, LocationSummary::kCallOnSlowPath);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_temp(0, Location::RequiresRegister());
  locs->set_temp(1, Location::RequiresRegister());
  locs->set_out(0, Location::SameAsFirstInput());
  return locs;
}

void RayaVecCheckInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register index = locs()->in(0).reg();
  const Register array = locs()->in(1).reg();
  const Register length = locs()->temp(0).reg();
  const Register t = locs()->temp(1).reg();
  auto* slow = new RayaCheckErrorSlowPath(this, length, index, t);
  compiler->AddSlowPathCode(slow);
  __ LoadCompressedSmi(
      length, compiler::FieldAddress(
                  array, compiler::target::TypedDataBase::length_offset()));
  __ SmiUntag(length);
  // index <u length (a negative index is huge), then length - index >= n.
  __ cmpq(index, length);
  __ j(ABOVE_EQUAL, slow->entry_label());
  __ movq(t, length);
  __ subq(t, index);
  __ cmpq(t, compiler::Immediate(n()));
  __ j(LESS, slow->entry_label());
}

LocationSummary* RayaVecGatherInstr::MakeLocationSummary(Zone* zone,
                                                         bool opt) const {
  const bool z = TargetIsa() == Isa::kAvx512;
  const intptr_t fpu_temps = z ? 0 : 3;
  LocationSummary* locs = new (zone) LocationSummary(
      zone, 3, 2 + fpu_temps, LocationSummary::kCallOnSlowPath);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresFpuRegister());
  locs->set_in(2, Location::RequiresRegister());
  locs->set_temp(0, Location::RequiresRegister());  // length
  locs->set_temp(1, Location::RequiresRegister());  // data, then an index
  for (intptr_t i = 0; i < fpu_temps; i++) {
    locs->set_temp(2 + i, Location::RequiresFpuRegister());
  }
  locs->set_out(0, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecGatherInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const intptr_t w = width();
  const Register table = locs()->in(0).reg();
  const int idx = F(locs()->in(1));
  const Register offset = locs()->in(2).reg();
  const Register length = locs()->temp(0).reg();
  const Register data = locs()->temp(1).reg();
  const int d = F(locs()->out(0));
  const bool z = TargetIsa() == Isa::kAvx512;
  VX v(compiler->assembler(), w);

  __ LoadCompressedSmi(
      length, compiler::FieldAddress(
                  table, compiler::target::TypedDataBase::length_offset()));
  __ SmiUntag(length);
  const int lanes = z ? kZ1 : F(locs()->temp(2));
  // lanes = idx + offset.
  {
    const int off = z ? kZ0 : F(locs()->temp(3));
    v.Broadcast(off, offset);
    v.Op3(k0F, kPp66, 0xD4, 1, lanes, idx, off);
  }
  auto* slow = new RayaGatherErrorSlowPath(this, length, data, lanes, w);
  compiler->AddSlowPathCode(slow);
  if (z) {
    // VPCMPUQ k1, lanes, length (splat), NLT; any -> slow.
    v.Broadcast(kZ0, length);
    v.Put(Evex(k0F3A, kPp66, 1, L(w), 0x1E, kK1, lanes, kZ0, nullptr, 5));
    // KORTESTB k1, k1.
    v.Put(Vex(k0F, kPp66, 0, 0, 0x98, kK1, 0, kK1, nullptr));
    __ j(NOT_ZERO, slow->entry_label());
    __ movq(data, compiler::FieldAddress(
                      table, compiler::target::PointerBase::data_offset()));
    // KXNORB k2, k2, k2: every lane.
    v.Put(Vex(k0F, kPp66, 0, 1, 0x46, kK2, kK2, kK2, nullptr));
    const Mem m = VSib(data, lanes, 3);
    v.Put(Evex(k0F38, kPp66, 1, L(w), 0x93, d, 0, 0, &m, -1, kK2));
    return;
  }
  if (v.sse()) {
    // Lane by lane: lane 0, then lane 1.
    const int t = F(locs()->temp(4));
    __ movq(data, compiler::FieldAddress(
                      table, compiler::target::PointerBase::data_offset()));
    for (int i = 0; i < 2; i++) {
      const int src = i == 0 ? lanes : t;
      if (i == 1) UpperHalf(compiler->assembler(), 16, t, lanes);
      __ movq(TMP, static_cast<XmmRegister>(src));
      __ cmpq(TMP, length);
      __ j(ABOVE_EQUAL, slow->entry_label());
      __ movsd(i == 0 ? static_cast<XmmRegister>(d) : FpuTMP,
               compiler::Address(data, TMP, TIMES_8, 0));
    }
    v.Put(Sse(0x66, k0F, false, 0x14, d, FpuTMP, nullptr));  // UNPCKLPD
    return;
  }
  // AVX2: ok = (length > lane) & ~(0 > lane); all ok, else slow.
  const int a = F(locs()->temp(3)), b = F(locs()->temp(4));
  v.Broadcast(a, length);
  v.Op3(k0F38, kPp66, 0x37, 0, a, a, lanes);  // VPCMPGTQ a, len, lanes
  v.Zero(b);
  v.Op3(k0F38, kPp66, 0x37, 0, b, b, lanes);  // VPCMPGTQ b, 0, lanes
  v.AndNot(a, b, a);                          // ~b & a
  v.Ones(b);
  v.Op2(k0F38, kPp66, 0x17, 0, a, b);         // VPTEST a, b: CF = (~a & b) == 0
  __ j(NOT_CARRY, slow->entry_label());
  __ movq(data, compiler::FieldAddress(
                    table, compiler::target::PointerBase::data_offset()));
  // VGATHERQPD d, [data + lanes * 8], b (b: all ones, cleared by it).
  const Mem m = VSib(data, lanes, 3);
  v.Put(Vex(k0F38, kPp66, 1, L(w), 0x93, d, b, 0, &m));
}

}  // namespace dart

#endif  // defined(TARGET_ARCH_X64)
