// Raya (SP-019): the CPU matrix unit from Raya. Raya is Riptide's fork of
// the Dart SDK; see RAYA_PATCHES.md.
//
// Matrix multiply C = A · op(B), row-major, exported as C symbols that Raya
// code binds with leaf @Native calls (no handles, no copies: typed data is
// passed by address). Three element types:
//
//   raya_matmul_f32  float   x float   -> float   (rounded, like any f32 GEMM)
//   raya_matmul_i8   int8    x int8    -> int32   (exact for k < 2^17)
//   raya_matmul_i16  int16   x int16   -> int64   (exact for k < 2^33)
//
// `b_rows` selects op(B): 1 when B holds the n columns of the product as rows
// (n x k, so C = A · Bᵀ: dot products of rows, the Gram matrix X · Xᵀ when
// B == A), 0 when B is an ordinary k x n matrix.
//
// On Apple arm64 CPUs with SME (M4/M5, A18 and later) the work runs on the
// CPU's matrix unit: outer products (FMOPA/SMOPA) into the ZA tiles, 2 x 2
// tiles per block, operands packed into k-major panels first. int16 -> int64
// needs FEAT_SME_I16I64. Everywhere else a portable loop computes the same
// result (bit-identical for the integer types; f32 sums in the same k order
// with one rounding per step, so it can differ from the SME result in the last
// bits, as any two f32 GEMMs do).
//
// raya_matrix_features() reports what the current CPU uses (bit 0: SME f32,
// bit 1: SME int8, bit 2: SME int16 -> int64).

// Apple arm64 (macOS, iOS): every raya_matmul_* comes from raya_matrix_kernels_apple_arm64.S, which Raya generates
// (tools/raya_matrix_gen/matrix_gen.ray): 17 modes on the CPU's matrix unit, all cores, with a portable fallback.
// Everywhere else this file's portable path provides raya_matmul_f32 / i8 / i16.
#if !(defined(__APPLE__) && defined(__aarch64__))

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

// SME only on Apple: clang's streaming functions call the runtime helper
// __arm_get_current_vg (unwind info), which Apple's runtime provides and the
// Android NDK's doesn't (an Android debug engine failed to link). Linux and
// Android use the portable path.
#if defined(__aarch64__) && defined(__APPLE__) && defined(__clang__) &&        \
    __clang_major__ >= 18
#define RAYA_MATRIX_SME 1
#include <arm_sme.h>
#endif

// Exported from the executable: Raya code binds these through leaf @Native
// calls, which resolve them in the process. On Windows that takes
// __declspec(dllexport) (and /EXPORT in runtime/bin/BUILD.gn, which also
// links this object into the executable).
#if defined(_WIN32)
#define RAYA_MATRIX_EXPORT extern "C" __declspec(dllexport)
#else
#define RAYA_MATRIX_EXPORT                                                     \
  extern "C" __attribute__((visibility("default"))) __attribute__((used))
#endif

namespace {

enum : int32_t {
  kSmeF32 = 1 << 0,
  kSmeI8 = 1 << 1,
  kSmeI16I64 = 1 << 2,
};

int32_t DetectFeatures() {
  int32_t f = 0;
  // RAYA_MATRIX_PORTABLE=1 forces the portable path (tests, comparisons).
  const char* portable = getenv("RAYA_MATRIX_PORTABLE");
  if (portable != nullptr && strcmp(portable, "1") == 0) return 0;
#if defined(RAYA_MATRIX_SME)
#if defined(__APPLE__)
  auto has = [](const char* name) {
    int v = 0;
    size_t len = sizeof(v);
    return sysctlbyname(name, &v, &len, nullptr, 0) == 0 && v != 0;
  };
  if (has("hw.optional.arm.FEAT_SME")) {
    if (has("hw.optional.arm.SME_F32F32")) f |= kSmeF32;
    if (has("hw.optional.arm.SME_I8I32")) f |= kSmeI8;
    if (has("hw.optional.arm.FEAT_SME_I16I64")) f |= kSmeI16I64;
  }
#endif
#endif
  return f;
}

int32_t Features() {
  static int32_t features = -1;
  if (features < 0) features = DetectFeatures();
  return features;
}

// ---------------------------------------------------------------------------
// Portable path.

template <typename T, typename Acc, typename Out>
void Portable(const T* a, const T* b, Out* c, int64_t m, int64_t n, int64_t k,
              bool b_rows) {
  for (int64_t i = 0; i < m; i++) {
    for (int64_t j = 0; j < n; j++) {
      Acc s = 0;
      for (int64_t q = 0; q < k; q++) {
        const T bv = b_rows ? b[j * k + q] : b[q * n + j];
        s += static_cast<Acc>(a[i * k + q]) * static_cast<Acc>(bv);
      }
      c[i * n + j] = static_cast<Out>(s);
    }
  }
}

// ---------------------------------------------------------------------------
// Packing. A block of `rows` operand rows (rows of A, or columns of the
// product taken from B) becomes k-major panels: for each group of `g`
// consecutive k values, `rows` x g elements, row by row. g is 1 for f32 (FMOPA
// takes one k per lane) and 4 for the integer types (SMOPA sums 4 k per lane).
// Rows past the matrix end and k past its end are zero.

template <typename T>
void PackRows(const T* src, int64_t total_rows, int64_t k, int64_t row0,
              int64_t rows, int64_t g, int64_t kp, T* dst) {
  // src row r, element q is src[r * k + q].
  memset(dst, 0, sizeof(T) * rows * kp);
  for (int64_t r = 0; r < rows && row0 + r < total_rows; r++) {
    const T* s = src + (row0 + r) * k;
    for (int64_t q = 0; q < k; q++) {
      dst[(q / g) * rows * g + r * g + (q % g)] = s[q];
    }
  }
}

template <typename T>
void PackColumns(const T* src, int64_t n, int64_t k, int64_t col0,
                 int64_t cols, int64_t g, int64_t kp, T* dst) {
  // src is k x n: column c, element q is src[q * n + c].
  memset(dst, 0, sizeof(T) * cols * kp);
  for (int64_t q = 0; q < k; q++) {
    const T* s = src + q * n;
    for (int64_t c = 0; c < cols && col0 + c < n; c++) {
      dst[(q / g) * cols * g + c * g + (q % g)] = s[col0 + c];
    }
  }
}

#if defined(RAYA_MATRIX_SME)

// The ACLE keywords must come before the target attribute (clang 23).
#define RAYA_SME_FN                                                            \
  __arm_locally_streaming __arm_new("za")                                      \
      __attribute__((target("+sme,+sme-i16i64")))

// Each kernel walks every block of C. Ap holds the A panels (block after
// block, `bm` rows each), Bp the B panels (`bn` columns each); kg is the
// number of k groups.

RAYA_SME_FN void SmeF32(const float* Ap, const float* Bp, float* c, int64_t m,
                        int64_t n, int64_t kg) {
  const int64_t vl = svcntsw();  // rows (and columns) of one ZA32 tile
  const int64_t bm = 2 * vl, bn = 2 * vl;
  const svbool_t all = svptrue_b32();
  for (int64_t i0 = 0; i0 < m; i0 += bm) {
    const float* ap = Ap + (i0 / bm) * bm * kg;
    for (int64_t j0 = 0; j0 < n; j0 += bn) {
      const float* bp = Bp + (j0 / bn) * bn * kg;
      svzero_za();
      for (int64_t q = 0; q < kg; q++) {
        const svfloat32_t a0 = svld1_f32(all, ap + q * bm);
        const svfloat32_t a1 = svld1_f32(all, ap + q * bm + vl);
        const svfloat32_t b0 = svld1_f32(all, bp + q * bn);
        const svfloat32_t b1 = svld1_f32(all, bp + q * bn + vl);
        svmopa_za32_f32_m(0, all, all, a0, b0);
        svmopa_za32_f32_m(1, all, all, a0, b1);
        svmopa_za32_f32_m(2, all, all, a1, b0);
        svmopa_za32_f32_m(3, all, all, a1, b1);
      }
      const svbool_t c0 = svwhilelt_b32(j0, n), c1 = svwhilelt_b32(j0 + vl, n);
      for (int64_t r = 0; r < vl; r++) {
        if (i0 + r < m) {
          float* row = c + (i0 + r) * n + j0;
          svst1_hor_za32(0, r, c0, row);
          svst1_hor_za32(1, r, c1, row + vl);
        }
        if (i0 + vl + r < m) {
          float* row = c + (i0 + vl + r) * n + j0;
          svst1_hor_za32(2, r, c0, row);
          svst1_hor_za32(3, r, c1, row + vl);
        }
      }
    }
  }
}

RAYA_SME_FN void SmeI8(const int8_t* Ap, const int8_t* Bp, int32_t* c,
                       int64_t m, int64_t n, int64_t kg) {
  const int64_t vl = svcntsw();  // 32-bit lanes: rows of one ZA32 tile
  const int64_t bm = 2 * vl, bn = 2 * vl;
  const svbool_t all8 = svptrue_b8();
  for (int64_t i0 = 0; i0 < m; i0 += bm) {
    const int8_t* ap = Ap + (i0 / bm) * bm * 4 * kg;
    for (int64_t j0 = 0; j0 < n; j0 += bn) {
      const int8_t* bp = Bp + (j0 / bn) * bn * 4 * kg;
      svzero_za();
      for (int64_t q = 0; q < kg; q++) {
        const svint8_t a0 = svld1_s8(all8, ap + q * bm * 4);
        const svint8_t a1 = svld1_s8(all8, ap + q * bm * 4 + vl * 4);
        const svint8_t b0 = svld1_s8(all8, bp + q * bn * 4);
        const svint8_t b1 = svld1_s8(all8, bp + q * bn * 4 + vl * 4);
        svmopa_za32_s8_m(0, all8, all8, a0, b0);
        svmopa_za32_s8_m(1, all8, all8, a0, b1);
        svmopa_za32_s8_m(2, all8, all8, a1, b0);
        svmopa_za32_s8_m(3, all8, all8, a1, b1);
      }
      const svbool_t c0 = svwhilelt_b32(j0, n), c1 = svwhilelt_b32(j0 + vl, n);
      for (int64_t r = 0; r < vl; r++) {
        if (i0 + r < m) {
          int32_t* row = c + (i0 + r) * n + j0;
          svst1_hor_za32(0, r, c0, row);
          svst1_hor_za32(1, r, c1, row + vl);
        }
        if (i0 + vl + r < m) {
          int32_t* row = c + (i0 + vl + r) * n + j0;
          svst1_hor_za32(2, r, c0, row);
          svst1_hor_za32(3, r, c1, row + vl);
        }
      }
    }
  }
}

RAYA_SME_FN void SmeI16(const int16_t* Ap, const int16_t* Bp, int64_t* c,
                        int64_t m, int64_t n, int64_t kg) {
  const int64_t vl = svcntsd();  // 64-bit lanes: rows of one ZA64 tile
  const int64_t bm = 2 * vl, bn = 4 * vl;  // 2 x 4 of the 8 ZA64 tiles
  const svbool_t all16 = svptrue_b16();
  for (int64_t i0 = 0; i0 < m; i0 += bm) {
    const int16_t* ap = Ap + (i0 / bm) * bm * 4 * kg;
    for (int64_t j0 = 0; j0 < n; j0 += bn) {
      const int16_t* bp = Bp + (j0 / bn) * bn * 4 * kg;
      svzero_za();
      for (int64_t q = 0; q < kg; q++) {
        const int16_t* aq = ap + q * bm * 4;
        const int16_t* bq = bp + q * bn * 4;
        const svint16_t a0 = svld1_s16(all16, aq);
        const svint16_t a1 = svld1_s16(all16, aq + vl * 4);
        const svint16_t b0 = svld1_s16(all16, bq);
        const svint16_t b1 = svld1_s16(all16, bq + vl * 4);
        const svint16_t b2 = svld1_s16(all16, bq + 2 * vl * 4);
        const svint16_t b3 = svld1_s16(all16, bq + 3 * vl * 4);
        svmopa_za64_s16_m(0, all16, all16, a0, b0);
        svmopa_za64_s16_m(1, all16, all16, a0, b1);
        svmopa_za64_s16_m(2, all16, all16, a0, b2);
        svmopa_za64_s16_m(3, all16, all16, a0, b3);
        svmopa_za64_s16_m(4, all16, all16, a1, b0);
        svmopa_za64_s16_m(5, all16, all16, a1, b1);
        svmopa_za64_s16_m(6, all16, all16, a1, b2);
        svmopa_za64_s16_m(7, all16, all16, a1, b3);
      }
      const svbool_t c0 = svwhilelt_b64(j0, n), c1 = svwhilelt_b64(j0 + vl, n),
                     c2 = svwhilelt_b64(j0 + 2 * vl, n),
                     c3 = svwhilelt_b64(j0 + 3 * vl, n);
      for (int64_t r = 0; r < vl; r++) {
        if (i0 + r < m) {
          int64_t* row = c + (i0 + r) * n + j0;
          svst1_hor_za64(0, r, c0, row);
          svst1_hor_za64(1, r, c1, row + vl);
          svst1_hor_za64(2, r, c2, row + 2 * vl);
          svst1_hor_za64(3, r, c3, row + 3 * vl);
        }
        if (i0 + vl + r < m) {
          int64_t* row = c + (i0 + vl + r) * n + j0;
          svst1_hor_za64(4, r, c0, row);
          svst1_hor_za64(5, r, c1, row + vl);
          svst1_hor_za64(6, r, c2, row + 2 * vl);
          svst1_hor_za64(7, r, c3, row + 3 * vl);
        }
      }
    }
  }
}

__arm_locally_streaming __attribute__((target("+sme"))) int64_t StreamingBytes() {
  return svcntsb();
}

// Packs every panel of A and B, then runs `kernel` in streaming mode.
template <typename T, typename Out, typename Kernel>
void RunSme(const T* a, const T* b, Out* c, int64_t m, int64_t n, int64_t k,
            bool b_rows, int64_t g, int64_t lanes_bm, int64_t lanes_bn,
            Kernel kernel) {
  const int64_t kp = (k + g - 1) / g * g;  // k padded to whole groups
  const int64_t mb = (m + lanes_bm - 1) / lanes_bm, nb = (n + lanes_bn - 1) / lanes_bn;
  T* ap = static_cast<T*>(malloc(sizeof(T) * mb * lanes_bm * kp));
  T* bp = static_cast<T*>(malloc(sizeof(T) * nb * lanes_bn * kp));
  for (int64_t i = 0; i < mb; i++) {
    PackRows(a, m, k, i * lanes_bm, lanes_bm, g, kp, ap + i * lanes_bm * kp);
  }
  for (int64_t j = 0; j < nb; j++) {
    if (b_rows) {
      PackRows(b, n, k, j * lanes_bn, lanes_bn, g, kp, bp + j * lanes_bn * kp);
    } else {
      PackColumns(b, n, k, j * lanes_bn, lanes_bn, g, kp, bp + j * lanes_bn * kp);
    }
  }
  kernel(ap, bp, c, m, n, kp / g);
  free(ap);
  free(bp);
}

#endif  // defined(RAYA_MATRIX_SME)

}  // namespace

RAYA_MATRIX_EXPORT int32_t raya_matrix_features() {
  return Features();
}

RAYA_MATRIX_EXPORT void raya_matmul_f32(const float* a,
                                       const float* b,
                                       float* c,
                                       int64_t m,
                                       int64_t n,
                                       int64_t k,
                                       int64_t b_rows) {
  if (m <= 0 || n <= 0) return;
#if defined(RAYA_MATRIX_SME)
  if ((Features() & kSmeF32) != 0 && k > 0) {
    const int64_t vl = StreamingBytes() / 4;
    RunSme(a, b, c, m, n, k, b_rows != 0, 1, 2 * vl, 2 * vl, SmeF32);
    return;
  }
#endif
  Portable<float, float, float>(a, b, c, m, n, k, b_rows != 0);
}

RAYA_MATRIX_EXPORT void raya_matmul_i8(const int8_t* a,
                                      const int8_t* b,
                                      int32_t* c,
                                      int64_t m,
                                      int64_t n,
                                      int64_t k,
                                      int64_t b_rows) {
  if (m <= 0 || n <= 0) return;
#if defined(RAYA_MATRIX_SME)
  if ((Features() & kSmeI8) != 0 && k > 0) {
    const int64_t vl = StreamingBytes() / 4;
    RunSme(a, b, c, m, n, k, b_rows != 0, 4, 2 * vl, 2 * vl, SmeI8);
    return;
  }
#endif
  Portable<int8_t, int32_t, int32_t>(a, b, c, m, n, k, b_rows != 0);
}

RAYA_MATRIX_EXPORT void raya_matmul_i16(const int16_t* a,
                                       const int16_t* b,
                                       int64_t* c,
                                       int64_t m,
                                       int64_t n,
                                       int64_t k,
                                       int64_t b_rows) {
  if (m <= 0 || n <= 0) return;
#if defined(RAYA_MATRIX_SME)
  if ((Features() & kSmeI16I64) != 0 && k > 0) {
    const int64_t vl = StreamingBytes() / 8;
    RunSme(a, b, c, m, n, k, b_rows != 0, 4, 2 * vl, 4 * vl, SmeI16);
    return;
  }
#endif
  Portable<int16_t, int64_t, int64_t>(a, b, c, m, n, k, b_rows != 0);
}

#endif  // !(defined(__APPLE__) && defined(__aarch64__))
