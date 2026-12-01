// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-035): tuned per-CPU kernels for integer loop nests.
//
// The AOT front end (pkg/vm/lib/transformations/raya_nest.ray) finds
// rectangular loop nests, up to four deep, whose bounds don't change in the
// loop and whose body is one of
//
//     dst[e0] += x[e1] * y[e2];                      (accumulate form)
//     var s = 0; for (...) s += x[e1] * y[e2]; dst[e0] = s;   (reduce form)
//
// with every index e linear in the loop counters. It puts one call in front
// of the nest (RayaNest_run, runtime/lib/raya_nest.cc). That call describes
// the nest as a Nest below and hands it to Run. Run either does the whole
// nest with a kernel chosen for this CPU and returns true, or writes nothing
// and returns false; then the original loops run unchanged.
//
// Run returns false unless every index of every access is in range, the
// destination's memory overlaps neither source, and the shape is one it has
// a kernel for: a matrix product (GEMM), a 1-D or 2-D correlation
// (FIR filters, 2-D convolutions) or a full 1-D convolution (polynomial
// products). Integer adds wrap, so adding the products in another order
// gives the same bits; see raya_nest_kernels.cc for why each kernel's
// partial sums are exact.
//
// This file and raya_nest_kernels.cc don't depend on the VM, so the
// standalone test and benchmark (benchmarks/RayaIntVec/kernels/) build them
// directly.

#ifndef RUNTIME_VM_RAYA_NEST_KERNELS_H_
#define RUNTIME_VM_RAYA_NEST_KERNELS_H_

#include <stddef.h>
#include <stdint.h>

namespace dart {
namespace raya_nest {

// Element types of the typed-data lists, in this order (size = 1 << (e / 2),
// odd = signed).
enum Elem : int32_t {
  kU8 = 0,
  kI8 = 1,
  kU16 = 2,
  kI16 = 3,
  kU32 = 4,
  kI32 = 5,
  kU64 = 6,
  kI64 = 7,
};

constexpr int kMaxDepth = 4;

// One access: element base + sum of coef[l] * counter[l], counters from 0.
struct Array {
  void* data;
  int64_t length;  // in elements
  Elem elem;
  int64_t base;
  int64_t coef[kMaxDepth];
};

struct Nest {
  int32_t depth;  // 1..kMaxDepth; loop 0 is the outermost
  // Reduce form: dst[..] = sum over the innermost loop (dst's innermost
  // coefficient is 0). Otherwise dst[..] += a[..] * b[..] every iteration.
  bool reduce;
  int64_t trip[kMaxDepth];  // iteration counts
  Array dst;
  Array a;
  Array b;
};

// Kernel families, best last. A CPU gets the best one it has; SetIsaCap
// lowers it (tests run every family the CPU has).
enum Isa : int32_t {
  kIsaNone = 0,  // no kernels: Run returns false
  kIsaArmDot = 1,  // NEON with UDOT/SDOT (FEAT_DotProd)
  kIsaArmI8mm = 2,  // + USDOT, UMMLA (FEAT_I8MM)
  kIsaArmSve = 3,  // + SVE, 256-bit vectors or wider
  kIsaX64Vnni = 11,  // AVX-512 F/BW/VL + AVX512_VNNI
  kIsaX64Amx = 12,  // + AMX-INT8 tiles
};

Isa CpuIsa();     // what this CPU (and OS) supports
Isa ActiveIsa();  // CpuIsa() capped by SetIsaCap
void SetIsaCap(int32_t cap);  // < 0: no cap
const char* IsaName(Isa isa);
// Tests: use the widest kernel of the family at every size (normally small
// nests on Graviton3 take NEON, large ones SVE).
void SetWidest(bool widest);

// Runs the nest with a tuned kernel and returns true, or returns false having
// written nothing. *what (if not null) is the kernel's name, or why not.
bool Run(const Nest& nest, const char** what);

// A one-loop sum returned rather than stored (s += a[..] * b[..]): the sum
// of the products as Raya's int (modulo 2^64) in *sum, or false having read
// nothing it would act on. Only nest.a, nest.b, trip[0] and depth (1) are
// used.
bool RunDot(const Nest& nest, int64_t* sum, const char** what);

// The nest exactly as the loops would run it, in loop order (tests).
void RunScalar(const Nest& nest);

}  // namespace raya_nest
}  // namespace dart

#endif  // RUNTIME_VM_RAYA_NEST_KERNELS_H_
