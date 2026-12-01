// Raya (SP-034): the lane operations of the integer loop vectoriser
// (raya_simd_int.cc). A RayaInt* SimdOp carries one of them in its mask, with
// the lane width and an immediate, so one SimdOp kind per operand shape covers
// every op. Each backend lowers them: arm64 to one NEON instruction each,
// x64 to SSE4.1 sequences (and VNNI for the dot products when the CPU has it).

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_SIMD_INT_OPS_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_SIMD_INT_OPS_H_

#include <stdint.h>

namespace dart {

// Lanes are `width` bits (8, 16, 32 or 64) of a 128-bit vector, element k of
// the vector in lane k (little-endian byte order). "Lo"/"Hi" ops read the low
// or high half of their narrow operand. Widening ops take `width` = the
// narrow (source) lane width.
enum class RayaIntOp : int32_t {
  // Binary, lane-wise, (a, b) -> r at `width`.
  kAdd,
  kSub,
  kMul,  // width 8, 16, 32 (arm64 has no 64-bit lane multiply)
  kAnd,
  kOr,
  kXor,
  // r = the low halves of the lanes of a, then those of b, as lanes of
  // `width` (truncating narrow of two vectors of 2 * width lanes).
  kNarrowPair,
  // Widening multiply: r (2 * width lanes) = a.half * b.half.
  kUMulLo,
  kUMulHi,
  kSMulLo,
  kSMulHi,
  // Widening add: r (2 * width lanes) = a (2 * width) + b.half.
  kUAddWLo,
  kUAddWHi,
  kSAddWLo,
  kSAddWHi,
  // Unary, a -> r.
  kNeg,
  kNot,
  kShl,   // imm = shift, 0 < shift < width
  kUShr,  // imm = shift, 0 < shift <= width
  kSShr,  // imm = shift, 0 < shift <= width
  // Widen: r (2 * width lanes) = a.half zero/sign-extended.
  kUExtLo,
  kUExtHi,
  kSExtLo,
  kSExtHi,
  // Pairwise widening add: r (2 * width lanes) lane i = a[2i] + a[2i+1].
  kUAddPairs,
  kSAddPairs,
  // Accumulating (acc, a) -> acc: acc (2 * width lanes) += pairwise sums.
  kUAccPairs,
  kSAccPairs,
  // Accumulating (acc, a, b) -> acc.
  kMla,      // acc += a * b at width (8, 16, 32)
  kUMlalLo,  // acc (2 * width) += a.half * b.half
  kUMlalHi,
  kSMlalLo,
  kSMlalHi,
  kUDot,  // width 8: acc (4 x 32) lane i += sum of 4 byte products, unsigned
  kSDot,  // signed bytes
  // Reductions (a: 2 x 64) -> int64: lane 0 op lane 1.
  kReduceAdd,
  kReduceAnd,
  kReduceOr,
  kReduceXor,
  kCount,
};

struct RayaIntMask {
  static constexpr intptr_t Encode(RayaIntOp op,
                                   intptr_t width,
                                   intptr_t imm = 0) {
    return static_cast<intptr_t>(op) | (WidthCode(width) << 8) | (imm << 12);
  }
  static constexpr RayaIntOp Op(intptr_t mask) {
    return static_cast<RayaIntOp>(mask & 0xff);
  }
  static constexpr intptr_t Width(intptr_t mask) {
    return static_cast<intptr_t>(8) << ((mask >> 8) & 0x3);
  }
  // 0..3 for 8, 16, 32, 64 (the NEON size field).
  static constexpr intptr_t Size(intptr_t mask) { return (mask >> 8) & 0x3; }
  static constexpr intptr_t Imm(intptr_t mask) { return (mask >> 12) & 0x7f; }
  static constexpr intptr_t WidthCode(intptr_t width) {
    return width == 8 ? 0 : width == 16 ? 1 : width == 32 ? 2 : 3;
  }
};

const char* RayaIntOpName(RayaIntOp op);

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_SIMD_INT_OPS_H_
