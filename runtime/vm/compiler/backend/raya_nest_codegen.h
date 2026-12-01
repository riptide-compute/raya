// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-036): the compiler's own vector code for two loop-nest shapes,
// emitted in place of a call (no native call, no runtime kernel):
//
//   byte dot product      s += a[i] * b[i]            (Uint8List x Uint8List,
//                                                      Int8List x Int8List)
//   polynomial product    c[i + j] += a[i] * b[j]     (the same byte lists,
//                                                      Int32List, Uint32List,
//                                                      Int64List, Uint64List c)
//
// The AOT front end (pkg/vm/lib/transformations/raya_nest.ray) puts a call to
// rayaNestDotCodegen / rayaNestPolyCodegen (raya:_internal) in front of the
// runtime kernel call it already makes for these nests. TryReplaceStaticCall
// turns that call into one RayaNestInstr; its EmitNativeCode
// (raya_nest_codegen_arm64.cc, raya_nest_codegen_x64.cc) writes the whole nest
// as straight-line vector loops:
//
//   arm64: NEON UDOT / SDOT; on 256-bit SVE (Graviton3) the long dot
//          products use SVE UDOT / SDOT with predicated tails.
//   x64:   AVX-512 VNNI (VPDPBUSD, one side moved to the other signedness and
//          the difference added back), AVX2 (VPMADDWD on widened bytes) for
//          the dot product where the CPU has no AVX-512 VNNI.
//
// Which path runs is decided at run time from rayaNestCodegenCpu (bits below,
// set by runtime/lib/raya_nest.cc from the CPU), so a snapshot runs on any
// CPU of its architecture; with no usable bit the code says "not run" at
// once and the kernel call (then the loops) do the nest as before.
//
// Exactness. Integer adds wrap modulo 2^64 (and a 32-bit list keeps the low
// 32 bits), so any order of the same products gives the same bits. The
// vector code adds products in 32-bit lanes; range analysis over the element
// types bounds every lane so that it never overflows before it is widened:
//   - a byte product is at most 255 * 255 = 65025 (unsigned) or 16384 in
//     magnitude (signed); a UDOT/SDOT/VPDPBUSD step adds 4 of them to a lane;
//   - dot products widen their 32-bit lanes into 64-bit sums at least every
//     16384 steps (16384 * 4 * 65025 < 2^32 unsigned; x64: 16384 * 4 * 255 *
//     128 < 2^31 signed);
//   - polynomial products take the taps 256 at a time, so a lane holds at
//     most 256 * 65025 < 2^31 before it is added (widened, for a 64-bit c)
//     to c.
// The code writes nothing unless every index the loops would use is in range
// and c's memory overlaps neither source, so an out-of-range index or an
// overlap gives the same RangeError, after the same writes, as before (the
// loops run).

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_NEST_CODEGEN_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_NEST_CODEGEN_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/allocation.h"

namespace dart {

class FlowGraph;
class ForwardInstructionIterator;
class StaticCallInstr;

class RayaNestCodegen : public AllStatic {
 public:
  // rayaNestCodegenCpu bits (runtime/lib/raya_nest.cc computes them).
  static constexpr int kArmDot = 0;        // bit 0: NEON UDOT/SDOT
  static constexpr int kArmSve256 = 1;     // bit 1: SVE, 256-bit vectors
  static constexpr int kX64Avx2 = 8;       // bit 8: AVX2 + BMI2
  static constexpr int kX64Avx512Vnni = 9;  // bit 9: AVX-512 F/BW/VL, VNNI,
                                            // VBMI

  // Dot products in [kSveDotMin, kSveDotMax) bytes use SVE on 256-bit SVE
  // CPUs (Graviton3, measured: NEON is faster below, and once both lists
  // stream from memory).
  static constexpr intptr_t kSveDotMin = 16384;
  static constexpr intptr_t kSveDotMax = 2 * 1024 * 1024;

  // Taps per pass of a polynomial product (exactness bound above).
  static constexpr intptr_t kPolyTaps = 256;
  // Outputs per pass over a staging buffer (arm64) or window table (x64).
  static constexpr intptr_t kPolySegment = 256;

  static bool TryReplaceStaticCall(FlowGraph* flow_graph,
                                   ForwardInstructionIterator* iterator,
                                   StaticCallInstr* call);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_NEST_CODEGEN_H_
