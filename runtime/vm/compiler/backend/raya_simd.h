// Raya (SP-008): native SIMD on arm64. Raya is SplitClub's fork of the
// Dart SDK; see RAYA_PATCHES.md.

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_SIMD_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_SIMD_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/compiler/backend/flow_graph.h"

namespace dart {

class ForwardInstructionIterator;
class StaticCallInstr;

// Three things, all arm64 only (other targets keep the upstream code):
//
// 1. `@pragma('raya:simd', '<op>')` intrinsics. A static function (or an
//    extension member) carrying the pragma, whose signature matches the op,
//    is replaced at its call sites by one SimdOp (fma, horizontal sum and dot,
//    lane min/max, floor/ceil/truncate/round, numeric conversions, Int32x4
//    multiply, compares and shifts, Float64x2 compares and select). The
//    function's own Dart body is the fallback everywhere else (stock Dart,
//    other targets, tear-offs), so code stays portable. package:raya_simd is
//    the public API; the op table is kIntrinsics in raya_simd.cc.
//    Flag: --raya-simd (default on).
//
// 2. Shuffle fusion: `a * b.shuffle(<broadcast>)` becomes one
//    multiply-by-element (FMUL Vd.4S, Vn.4S, Vm.S[lane]).
//
// 3. Loop vectorisation (AOT, --raya-simd-vectorize, default on). An innermost
//    counted loop `for (i = start; i < n; i++)` over Float32List/Float64List
//    elements at index i, with no loop-carried value other than i, gets a
//    4-elements-per-iteration copy in front of it; the original loop runs the
//    tail. Legality is proven, never assumed:
//      - every array is an internal typed-data object (exact cid, not a view
//        or external), so two arrays are either the same object or disjoint;
//        every access is at index i, so lanes never interact;
//      - the vector loop runs while i + 4 <= min(n, every array's length), so
//        it never needs a bounds check and the scalar loop meets any
//        out-of-range index (and throws) exactly where it did before;
//      - the body holds only typed-data loads and stores at i, double
//        arithmetic (+ - * /, negate, sqrt, square), float<->double
//        conversions, loop invariants and if/else diamonds whose arms are
//        pure (turned into compare + select);
//      - Dart computes in double even for Float32List elements, so the vector
//        body does too (Float64x2 lanes, float lanes widened with FCVTL and
//        narrowed with FCVTN): results are bit-identical to the scalar loop.
//    Reductions (s += a[i]) are left alone: reassociating them would change
//    the rounding.
class RayaSimd : public AllStatic {
 public:
  static bool TryReplaceStaticCall(FlowGraph* flow_graph,
                                   ForwardInstructionIterator* iterator,
                                   StaticCallInstr* call);

  // Shuffle fusion, then (AOT) loop vectorisation.
  static bool Optimize(FlowGraph* flow_graph);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_SIMD_H_
