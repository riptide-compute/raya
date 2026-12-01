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
//    elements at index i, with no loop-carried value other than i and
//    reductions (3c), gets a 4-elements-per-iteration copy in front of it; the
//    original loop runs the tail. Legality is proven, never assumed:
//      - every array is an internal typed-data object (exact cid, not a view
//        or external), so two arrays are either the same object or disjoint;
//        every access is at index i, so lanes never interact;
//      - the vector loop runs while i + 4 <= min(n, every array's length), so
//        it never needs a bounds check and the scalar loop meets any
//        out-of-range index (and throws) exactly where it did before; Raya
//        (SP-022): when start >= 0 isn't proven, the preheader clamps the
//        vector loop's limit to start for a negative start (branch-free:
//        limit += (start - limit) & (start >> 63)), so it runs no iteration
//        and the scalar loop throws at index start as before;
//      - the body holds only typed-data loads and stores at i, double
//        arithmetic (+ - * /, negate, sqrt, square), float<->double
//        conversions, loop invariants and if/else diamonds whose arms are
//        pure (turned into compare + select);
//      - Dart computes in double even for Float32List elements, so the vector
//        body does too (Float64x2 lanes, float lanes widened with FCVTL and
//        narrowed with FCVTN): results are bit-identical to the scalar loop,
//        except where 3a proves float lanes give the same bits.
//
// 3a. Exact float lanes (Raya (SP-022), --raya-simd-f32-exact, default on). A
//    double op is computed in Float32x4 lanes (4 lanes per instruction, no
//    conversions) when
//      - it is + - * / (BinaryDoubleOp), sqrt, square or negate;
//      - every operand is float-exact: the widening (FloatToDouble) of a float
//        the body computes, or an invariant double constant c with
//        (double)(float)c == c (NaN excluded); and
//      - every use of its result is a DoubleToFloat (so the scalar loop rounds
//        it to float at once).
//    Then the result is the same: binary64 has 53 >= 2 * 24 + 2 significand
//    bits, so for + - * / and sqrt of floats, rounding the exact result to
//    double and then to float equals rounding it straight to float
//    (S. A. Figueroa, "When is double rounding innocuous?", SIGNUM 1995); the
//    wider exponent range of double only defers overflow and underflow to the
//    final rounding, where float lanes meet them too. Negate is exact. One
//    caveat: if the first operand is a quiet NaN and the second a signalling
//    NaN, the float instruction returns the (quieted) second NaN and the
//    scalar loop the first (the widening quietens the signalling one, then
//    the first NaN wins); likewise the negation of a signalling NaN stays
//    signalling in float lanes (FNEG doesn't quieten) where the scalar loop's
//    widening quietens it. Both are NaN, only the payload differs, and Dart
//    doesn't define NaN payloads. Every non-NaN result is bit-identical. The
//    op's DoubleToFloat uses take its float lanes; its widened operands are
//    not widened for it (only if another use needs the double pair); a
//    constant operand is a Float32x4 splat made in the preheader. Chains
//    outside the rule (a[i] * b[i] + c[i]: the product is used by an add,
//    not a DoubleToFloat) stay in Float64x2 lanes.
//
// 3b. Float32 bodies (Raya (SP-022), opt-in): when the function the loop comes
//    from carries @pragma('raya:simd-f32') and every typed-data access of the
//    loop is to a Float32List, the whole vector body computes in Float32x4
//    lanes: every double op, comparison (Float32x4 compares, 32-bit masks)
//    and select (one BSL); invariant doubles are narrowed once in the
//    preheader and splatted. Results differ from the scalar loop the way C
//    float code differs from double code: that is the opt-in. The scalar tail
//    keeps double math. A pragma on an inlined callee applies to its loops
//    only (the function is found by the header's inlining id); loops mixing
//    Float64List and Float32List ignore it.
//
// 3c. Reductions (Raya (SP-022), --raya-simd-reductions, default on). Header
//    phis s = phi(s0, s op x), x a double the body computes or an invariant,
//    s used in the loop only by that one op (it may be used after the loop)
//    and the op only by the phi; a loop with a reduction needs no store.
//      - op max/min (MathMinMax on doubles, what math.max/math.min inline to):
//        always. Dart's double max/min return NaN if either input is NaN and
//        order -0.0 below +0.0; with those rules they are associative and
//        commutative as values, so any order gives the same value (only a NaN
//        payload could differ). The scalar MathMinMax is FMAX/FMIN on arm64,
//        the same instruction as the vector Float64x2Max/Min.
//      - op + (BinaryDoubleOp, either operand order): only under
//        @pragma('raya:reassociate') on the loop's function, since partial
//        sums change the rounding. s - x is not a reduction.
//    Each reduction gets two Float64x2 accumulators (4 partial results)
//    starting at the identity (-0.0 for +, so a sum of -0.0 stays -0.0;
//    -infinity for max; +infinity for min), updated once per vector
//    iteration. The vector exit combines acc_lo op acc_hi, then lane 0 op
//    lane 1, then op s0 last (an empty vector loop gives s0 exactly), and the
//    scalar loop finishes the tail from there. Reductions accumulate in
//    double, in a raya:simd-f32 body too. A diamond `m = a[i] > m ? a[i] : m`
//    is not a reduction here (its back-edge value is a join phi).
// 4. Integer loops (Raya (SP-034), raya_simd_int.cc, AOT, arm64 and x64,
//    --raya-simd-int-vectorize, default on). An innermost counted loop over
//    Int8/Uint8/Int16/Uint16/Int32/Uint32/Int64/Uint64List elements at
//    i or i + c (c loop invariant: convolutions, polynomial and matrix
//    products written as c[i + j] += a[i] * b[j]) gets a vector copy of
//    16 / (narrowest element bytes) elements per iteration (at least 4) in
//    front of it; the scalar loop runs the tail. Same legality rules as 3
//    (internal typed data, one store index per array, no loop-carried value
//    but i and reductions), and the results are bit-identical to the scalar
//    loop:
//      - every body value gets a lane width: the bits its uses need (a store
//        needs its element's bits; + - * & | ^ << negate and ~ need only the
//        low w bits of their operands to give the low w bits of the result;
//        >> and reductions need the exact value), capped by the narrowest
//        width holding the value exactly, from the element types and loop
//        invariants' ranges by interval arithmetic. Narrow lanes are exact
//        for the bits a use reads; a value is widened only where it is
//        proven exact. A 64-bit multiply is vectorised only when both
//        operands provably fit 32 bits (UMULL/SMULL); otherwise the loop
//        stays scalar;
//      - s = phi(s0, s op x) with op + (and s - x), &, |, ^ on int64:
//        reductions need no pragma, because int + wraps modulo 2^64 and is
//        associative there. Each vector iteration adds x into 2 x 64 lanes
//        with exact widening pairwise adds (UADDLP/UADALP); s + a * b on
//        bytes is one UDOT/SDOT per 16 pairs (FEAT_DotProd);
//      - c + a * b is one MLA, or UMLAL/SMLAL when the product widens;
//      - accesses at i + c: the vector loop runs no iteration when
//        start + c < 0 or |c| >= 2^61, and stops V - 1 elements before
//        length - c; a stored array must not share its element type with
//        an access at another index (they could be the same object).
// The lane ops are RAYA_SIMD_INT_OP_LIST SimdOps (raya_simd_int_ops.h).
class RayaLoopTransform : public ZoneObject {
 public:
  virtual ~RayaLoopTransform() {}
  virtual bool IsHeader(JoinEntryInstr* join) const = 0;
  virtual void Transform() = 0;
  virtual void FixPhiInputs() = 0;
};

class LoopInfo;

// Raya (SP-034, raya_simd_int.cc): the integer vectoriser for one loop, or
// nullptr; then the shared driver (transforms, DiscoverBlocks, phi repair,
// dominators). RayaVectorizeIntLoops does both for every loop.
RayaLoopTransform* RayaAnalyzeIntLoop(FlowGraph* flow_graph, LoopInfo* loop);
bool RayaApplyLoopTransforms(FlowGraph* flow_graph,
                             const GrowableArray<RayaLoopTransform*>& todo);
bool RayaVectorizeIntLoops(FlowGraph* flow_graph);
// Whether byte dot products may use UDOT/SDOT (arm64: --raya-simd-dotprod and
// FEAT_DotProd; x64: always, as PMADDWD or VNNI).
bool RayaSimdIntDotUsable();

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
