// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-035): tuned per-CPU kernels for integer loop nests. See
// raya_nest_kernels.h for what calls this and when.
//
// Shapes (after loops of one iteration are dropped and loops are flipped so
// the unit strides are +1):
//
//   GEMM   dst[i, j] (+)= sum_k A[i, k] * B[k, j]         bytes x bytes
//   CORR   dst[oy, ox] += sum_ty,tx w[ty, tx] * x[oy, ty, ox + tx]
//                                                           w bytes or int16
//   POLY   dst[p + q] += a[p] * b[q], turned into CORR with the taps reversed
//          and the data zero-padded in scratch memory
//
// Exactness. Every kernel adds products in 32-bit lanes. For a destination of
// 32 bits or fewer the stored value is the sum modulo 2^32 (or less), and
// 32-bit lanes compute exactly that sum modulo 2^32 whatever the order. For a
// 64-bit destination the work is split so no 32-bit partial sum can leave
// its range: unsigned x unsigned bytes give at most 65025 per product, so up
// to 65536 products stay below 2^32 (read back unsigned); signed products are
// bounded by max|w| * 255 and the split keeps their sums inside int32.
//
// x64 VPDPBUSD multiplies unsigned bytes by signed bytes. Byte x byte
// products go through it with one side moved to signed: s - 128. The sum
// changes by 128 times the sum of the other side over the same range, which
// is added back (a precomputed prefix or column sum).

#include "vm/raya_nest_kernels.h"

#include <stdlib.h>
#include <string.h>

#if defined(__clang__) && (defined(__x86_64__) || defined(_M_X64))
#define RAYA_NEST_X64 1
#include <immintrin.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#endif
#endif

#if defined(__clang__) && (defined(__aarch64__) || defined(_M_ARM64))
#define RAYA_NEST_ARM64 1
#include <arm_neon.h>
#if defined(__linux__) || defined(__ANDROID__)
#include <sys/auxv.h>
#include <sys/prctl.h>
// SVE kernels: Linux on 256-bit SVE (Graviton3).
#define RAYA_NEST_SVE 1
#include <arm_sve.h>
#endif
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#endif

namespace dart {
namespace raya_nest {

namespace {

// ---------------------------------------------------------------------------
// Elements, indices, the scalar nest.

inline int ElemShift(Elem e) {
  return static_cast<int>(e) >> 1;
}

inline int64_t LoadElem(const void* data, Elem e, int64_t i) {
  switch (e) {
    case kU8:
      return static_cast<const uint8_t*>(data)[i];
    case kI8:
      return static_cast<const int8_t*>(data)[i];
    case kU16:
      return static_cast<const uint16_t*>(data)[i];
    case kI16:
      return static_cast<const int16_t*>(data)[i];
    case kU32:
      return static_cast<const uint32_t*>(data)[i];
    case kI32:
      return static_cast<const int32_t*>(data)[i];
    case kU64:
      return static_cast<int64_t>(static_cast<const uint64_t*>(data)[i]);
    case kI64:
      return static_cast<const int64_t*>(data)[i];
  }
  return 0;
}

inline void StoreElem(void* data, Elem e, int64_t i, int64_t v) {
  switch (e) {
    case kU8:
    case kI8:
      static_cast<uint8_t*>(data)[i] = static_cast<uint8_t>(v);
      return;
    case kU16:
    case kI16:
      static_cast<uint16_t*>(data)[i] = static_cast<uint16_t>(v);
      return;
    case kU32:
    case kI32:
      static_cast<uint32_t*>(data)[i] = static_cast<uint32_t>(v);
      return;
    case kU64:
    case kI64:
      static_cast<uint64_t*>(data)[i] = static_cast<uint64_t>(v);
      return;
  }
}

// Wrapping int64 arithmetic (Raya's int).
inline int64_t WAdd(int64_t a, int64_t b) {
  return static_cast<int64_t>(static_cast<uint64_t>(a) +
                              static_cast<uint64_t>(b));
}
inline int64_t WMul(int64_t a, int64_t b) {
  return static_cast<int64_t>(static_cast<uint64_t>(a) *
                              static_cast<uint64_t>(b));
}

inline int64_t IndexOf(const Array& a, const int64_t* c, int depth) {
  int64_t r = a.base;
  for (int l = 0; l < depth; l++) r = WAdd(r, WMul(a.coef[l], c[l]));
  return r;
}

// Lowest and highest index the access reaches over the box; false if either
// leaves int64 (then it isn't in range either).
bool IndexRange(const Array& a, const Nest& n, int64_t* lo, int64_t* hi) {
  int64_t l = a.base, h = a.base;
  for (int i = 0; i < n.depth; i++) {
    int64_t t;
    if (__builtin_mul_overflow(a.coef[i], n.trip[i] - 1, &t)) return false;
    if (t < 0) {
      if (__builtin_add_overflow(l, t, &l)) return false;
    } else {
      if (__builtin_add_overflow(h, t, &h)) return false;
    }
  }
  *lo = l;
  *hi = h;
  return true;
}

bool InRange(const Array& a, const Nest& n) {
  int64_t lo, hi;
  return IndexRange(a, n, &lo, &hi) && lo >= 0 && hi < a.length;
}

bool Overlaps(const Array& x, const Array& y) {
  const uintptr_t x0 = reinterpret_cast<uintptr_t>(x.data);
  const uintptr_t x1 = x0 + (static_cast<uintptr_t>(x.length) << ElemShift(x.elem));
  const uintptr_t y0 = reinterpret_cast<uintptr_t>(y.data);
  const uintptr_t y1 = y0 + (static_cast<uintptr_t>(y.length) << ElemShift(y.elem));
  return x0 < y1 && y0 < x1;
}

// ---------------------------------------------------------------------------
// Scratch memory: one growing block per thread, reset per Run.

class Arena {
 public:
  ~Arena() { free(base_); }
  void Reset() { used_ = 0; }
  // 64-byte aligned, zeroed if asked; nullptr if out of memory.
  void* Take(size_t bytes, bool zero) {
    bytes = (bytes + 63) & ~static_cast<size_t>(63);
    if (used_ + bytes > cap_) {
      if (used_ != 0) {
        // Keep earlier blocks valid: a second block for this Run.
        void* p = nullptr;
        if (extra_count_ == kMaxExtra) return nullptr;
        if (posix_memalign_(&p, bytes) != 0) return nullptr;
        extra_[extra_count_++] = p;
        if (zero) memset(p, 0, bytes);
        return p;
      }
      free(base_);
      base_ = nullptr;
      cap_ = 0;
      size_t c = bytes < (1u << 16) ? (1u << 16) : bytes;
      void* p = nullptr;
      if (posix_memalign_(&p, c) != 0) return nullptr;
      base_ = static_cast<uint8_t*>(p);
      cap_ = c;
    }
    void* p = base_ + used_;
    used_ += bytes;
    if (zero) memset(p, 0, bytes);
    return p;
  }
  void ReleaseExtra() {
    for (int i = 0; i < extra_count_; i++) free(extra_[i]);
    extra_count_ = 0;
    // Don't keep huge blocks around.
    if (cap_ > (64u << 20)) {
      free(base_);
      base_ = nullptr;
      cap_ = 0;
    }
  }

 private:
  static int posix_memalign_(void** p, size_t bytes) {
#if defined(_WIN32)
    *p = malloc(bytes + 64);
    return *p == nullptr ? 1 : 0;  // unaligned is fine for the kernels
#else
    return posix_memalign(p, 64, bytes);
#endif
  }
  static constexpr int kMaxExtra = 8;
  uint8_t* base_ = nullptr;
  size_t cap_ = 0;
  size_t used_ = 0;
  void* extra_[kMaxExtra] = {};
  int extra_count_ = 0;
};

Arena& ThreadArena() {
  static thread_local Arena arena;
  return arena;
}

struct ArenaScope {
  ArenaScope() { ThreadArena().Reset(); }
  ~ArenaScope() { ThreadArena().ReleaseExtra(); }
  void* Take(size_t bytes, bool zero = false) {
    return ThreadArena().Take(bytes, zero);
  }
};

inline uint32_t Load32(const void* p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}

inline int64_t RoundUp(int64_t v, int64_t m) {
  return (v + m - 1) / m * m;
}

// ---------------------------------------------------------------------------
// Writing int32 lane sums into the destination.

struct DstRow {
  void* data;
  Elem elem;
  int64_t index;  // element index of the first output
};

// dst[k] = (store ? 0 : dst[k]) + v[k], k < n, with v read as signed or
// unsigned 32-bit (what matters only for 64-bit destinations).
void WriteRow(const DstRow& d, const int32_t* v, int64_t n, bool store,
              bool unsigned_sum) {
  switch (d.elem) {
    case kU8:
    case kI8: {
      uint8_t* p = static_cast<uint8_t*>(d.data) + d.index;
      if (store) {
        for (int64_t k = 0; k < n; k++) p[k] = static_cast<uint8_t>(v[k]);
      } else {
        for (int64_t k = 0; k < n; k++) p[k] = static_cast<uint8_t>(p[k] + v[k]);
      }
      return;
    }
    case kU16:
    case kI16: {
      uint16_t* p = static_cast<uint16_t*>(d.data) + d.index;
      if (store) {
        for (int64_t k = 0; k < n; k++) p[k] = static_cast<uint16_t>(v[k]);
      } else {
        for (int64_t k = 0; k < n; k++) {
          p[k] = static_cast<uint16_t>(p[k] + v[k]);
        }
      }
      return;
    }
    case kU32:
    case kI32: {
      uint32_t* p = static_cast<uint32_t*>(d.data) + d.index;
      const uint32_t* u = reinterpret_cast<const uint32_t*>(v);
      if (store) {
        memcpy(p, u, n * 4);
      } else {
        for (int64_t k = 0; k < n; k++) p[k] += u[k];
      }
      return;
    }
    case kU64:
    case kI64: {
      uint64_t* p = static_cast<uint64_t*>(d.data) + d.index;
      if (unsigned_sum) {
        const uint32_t* u = reinterpret_cast<const uint32_t*>(v);
        if (store) {
          for (int64_t k = 0; k < n; k++) p[k] = u[k];
        } else {
          for (int64_t k = 0; k < n; k++) p[k] += u[k];
        }
      } else {
        if (store) {
          for (int64_t k = 0; k < n; k++) {
            p[k] = static_cast<uint64_t>(static_cast<int64_t>(v[k]));
          }
        } else {
          for (int64_t k = 0; k < n; k++) {
            p[k] += static_cast<uint64_t>(static_cast<int64_t>(v[k]));
          }
        }
      }
      return;
    }
  }
}


// ---------------------------------------------------------------------------
// CORR kernels. A kernel computes int32 sums for `nblocks` blocks of
// `block` outputs, outputs o_begin + k into acc[k]:
//
//   acc[o] = sum_ty sum_u w[ty][u] * x_ty[o + u],  u in the block's range
//
// x_ty = xrows[ty]; taps are padded with zeros to txp (a multiple of 4).
// The block's u range is [u_begin, u_end), cut further (restrict) to the
// taps that meet x's nonzero indices [vlo, vhi) for some output of the block.
// A kernel reads x_ty[o0 .. o0 + txp + slack) for a block starting at o0.

struct CorrArgs {
  const uint8_t* const* xrows;
  const void* w;          // packed weights (layout per kernel)
  const int64_t* wprefix;  // VPDPBUSD poly: prefix sums of w (txp + 1)
  int64_t kh;
  int64_t txp;
  int64_t u_begin;
  int64_t u_end;
  bool restrict_taps;
  int64_t vlo;
  int64_t vhi;
};

inline void TapRange(const CorrArgs& g, int64_t o0, int64_t block,
                     int64_t* ulo, int64_t* uhi) {
  int64_t lo = g.u_begin, hi = g.u_end;
  if (g.restrict_taps) {
    const int64_t l2 = g.vlo - (o0 + block - 1);
    const int64_t h2 = g.vhi - o0;
    if (l2 > lo) lo = l2 & ~static_cast<int64_t>(3);
    if (h2 < hi) hi = RoundUp(h2 < 0 ? 0 : h2, 4);
    if (hi < lo) hi = lo;
  }
  *ulo = lo;
  *uhi = hi;
}

typedef void (*CorrFn)(int32_t* acc, int64_t o_begin, int64_t nblocks,
                       const CorrArgs& g);

enum WeightPack {
  kPackU8,     // uint8 [kh][txp]
  kPackSplit,  // uint8 low bytes [kh][txp], then int8 high bytes [kh][txp]
  kPackI16,    // int16 [kh][txp]
};

struct CorrKernel {
  CorrFn fn;
  const char* name;
  int64_t block;
  int64_t slack;
  WeightPack pack;
  bool x_shifted;  // x is scratch holding x ^ 0x80 (x - 128 as int8)
};

// ---------------------------------------------------------------------------
// GEMM kernels. The driver packs B once (per K chunk) and A per block of 8
// rows; the kernel writes int32 sums for those 8 rows x npad columns into
// tmp (row stride npad).

struct GemmPack {
  int64_t kpad;  // K rounded up (to 8 on arm64, 4 on x64)
  int64_t npad;  // N rounded up to the column block
};

typedef void (*GemmFn)(int32_t* tmp, const uint8_t* apanel,
                       const uint8_t* bpack, const int32_t* colsum,
                       const GemmPack& p);

struct GemmKernel {
  GemmFn fn;
  const char* name;
  int64_t mr;      // rows per A panel
  int64_t kgroup;  // K padding
  int64_t nblock;  // column block
  bool a_shifted;  // A packed as A ^ 0x80, colsum correction
  // Packing layouts (see the kernels).
  void (*pack_a)(uint8_t* out, const Array& a, int64_t i0, int64_t rows,
                 int64_t ai, int64_t ak, int64_t k0, int64_t kn,
                 const GemmPack& p);
  void (*pack_b)(uint8_t* out, int32_t* colsum, const Array& b, int64_t n,
                 int64_t bk, int64_t bj, int64_t k0, int64_t kn,
                 const GemmPack& p);
};

// ===========================================================================
// x64: AVX-512 VNNI.

#if defined(RAYA_NEST_X64)

#define RN_AVX512 \
  __attribute__((target("avx512f,avx512bw,avx512vl,avx512vnni")))

// 4 registers r of 16 int32 lanes m, holding outputs r + 4m, to 64
// consecutive int32s.
RN_AVX512 inline void Store4x16(int32_t* out, __m512i r0, __m512i r1,
                                __m512i r2, __m512i r3) {
  const __m512i t0 = _mm512_unpacklo_epi32(r0, r1);
  const __m512i t1 = _mm512_unpackhi_epi32(r0, r1);
  const __m512i t2 = _mm512_unpacklo_epi32(r2, r3);
  const __m512i t3 = _mm512_unpackhi_epi32(r2, r3);
  const __m512i u0 = _mm512_unpacklo_epi64(t0, t2);
  const __m512i u1 = _mm512_unpackhi_epi64(t0, t2);
  const __m512i u2 = _mm512_unpacklo_epi64(t1, t3);
  const __m512i u3 = _mm512_unpackhi_epi64(t1, t3);
  const __m512i v0 = _mm512_shuffle_i32x4(u0, u1, 0x44);
  const __m512i v1 = _mm512_shuffle_i32x4(u2, u3, 0x44);
  const __m512i v2 = _mm512_shuffle_i32x4(u0, u1, 0xEE);
  const __m512i v3 = _mm512_shuffle_i32x4(u2, u3, 0xEE);
  _mm512_storeu_si512(out + 0, _mm512_shuffle_i32x4(v0, v1, 0x88));
  _mm512_storeu_si512(out + 16, _mm512_shuffle_i32x4(v0, v1, 0xDD));
  _mm512_storeu_si512(out + 32, _mm512_shuffle_i32x4(v2, v3, 0x88));
  _mm512_storeu_si512(out + 48, _mm512_shuffle_i32x4(v2, v3, 0xDD));
}

// int16 taps (any of uint8/int8/int16 widened), x widened to int16:
// VPDPWSSD adds two products per int32 lane. Per 32 outputs, register 0
// holds the even outputs and register 1 the odd ones.
template <int NB>
RN_AVX512 void CorrX64Wssd(int32_t* acc, int64_t o_begin, int64_t nblocks,
                           const CorrArgs& g) {
  constexpr int64_t kBlock = 32 * NB;
  const __m512i ilo = _mm512_setr_epi32(0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5,
                                        21, 6, 22, 7, 23);
  const __m512i ihi = _mm512_setr_epi32(8, 24, 9, 25, 10, 26, 11, 27, 12, 28,
                                        13, 29, 14, 30, 15, 31);
  for (int64_t bi = 0; bi < nblocks; bi++) {
    const int64_t o0 = o_begin + bi * kBlock;
    int64_t ulo, uhi;
    TapRange(g, o0, kBlock, &ulo, &uhi);
    __m512i e[NB], o[NB];
    for (int s = 0; s < NB; s++) {
      e[s] = _mm512_setzero_si512();
      o[s] = _mm512_setzero_si512();
    }
    for (int64_t ty = 0; ty < g.kh; ty++) {
      const uint8_t* xr = g.xrows[ty] + o0;
      const int16_t* wr = static_cast<const int16_t*>(g.w) + ty * g.txp;
      for (int64_t u = ulo; u < uhi; u += 2) {
        const __m512i wb = _mm512_set1_epi32(static_cast<int>(Load32(wr + u)));
        for (int s = 0; s < NB; s++) {
          const __m512i x0 = _mm512_cvtepu8_epi16(_mm256_loadu_si256(
              reinterpret_cast<const __m256i*>(xr + 32 * s + u)));
          const __m512i x1 = _mm512_cvtepu8_epi16(_mm256_loadu_si256(
              reinterpret_cast<const __m256i*>(xr + 32 * s + u + 1)));
          e[s] = _mm512_dpwssd_epi32(e[s], x0, wb);
          o[s] = _mm512_dpwssd_epi32(o[s], x1, wb);
        }
      }
    }
    int32_t* out = acc + (o0 - o_begin);
    for (int s = 0; s < NB; s++) {
      _mm512_storeu_si512(out + 32 * s, _mm512_permutex2var_epi32(e[s], ilo, o[s]));
      _mm512_storeu_si512(out + 32 * s + 16,
                          _mm512_permutex2var_epi32(e[s], ihi, o[s]));
    }
  }
}

// uint8 taps x uint8 data, data shifted to int8 (x - 128): VPDPBUSD adds
// four products per lane; 128 * (sum of the taps used) is added back.
// Register r holds outputs r + 4m. One row of taps (poly).
template <int NB>
RN_AVX512 void CorrX64Busd(int32_t* acc, int64_t o_begin, int64_t nblocks,
                           const CorrArgs& g) {
  constexpr int64_t kBlock = 64 * NB;
  const uint8_t* wr = static_cast<const uint8_t*>(g.w);
  for (int64_t bi = 0; bi < nblocks; bi++) {
    const int64_t o0 = o_begin + bi * kBlock;
    int64_t ulo, uhi;
    TapRange(g, o0, kBlock, &ulo, &uhi);
    __m512i a[NB][4];
    for (int s = 0; s < NB; s++) {
      for (int r = 0; r < 4; r++) a[s][r] = _mm512_setzero_si512();
    }
    const uint8_t* xr = g.xrows[0] + o0;
    for (int64_t u = ulo; u < uhi; u += 4) {
      const __m512i wb = _mm512_set1_epi32(static_cast<int>(Load32(wr + u)));
      for (int s = 0; s < NB; s++) {
        for (int r = 0; r < 4; r++) {
          a[s][r] = _mm512_dpbusd_epi32(
              a[s][r], wb, _mm512_loadu_si512(xr + 64 * s + u + r));
        }
      }
    }
    const __m512i fix = _mm512_set1_epi32(
        static_cast<int>(static_cast<uint32_t>(
            static_cast<uint64_t>(g.wprefix[uhi] - g.wprefix[ulo]) << 7)));
    int32_t* out = acc + (o0 - o_begin);
    for (int s = 0; s < NB; s++) {
      Store4x16(out + 64 * s, _mm512_add_epi32(a[s][0], fix),
                _mm512_add_epi32(a[s][1], fix), _mm512_add_epi32(a[s][2], fix),
                _mm512_add_epi32(a[s][3], fix));
    }
  }
}

// GEMM: 8 rows x 32 columns per step. A panel [k/4][8 rows][4 bytes] holds
// A ^ 0x80 (signed, broadcast); B pack [n/32][k/4][32 cols][4 bytes]
// (unsigned). colsum[j] = sum_k B[k][j]; the true sum is acc + 128 colsum.
constexpr int64_t kX64Mr = 8;
constexpr int64_t kX64Nr = 32;

RN_AVX512 void GemmX64Busd(int32_t* tmp, const uint8_t* apanel,
                           const uint8_t* bpack, const int32_t* colsum,
                           const GemmPack& p) {
  const int64_t kq = p.kpad / 4;
  for (int64_t jb = 0; jb < p.npad / kX64Nr; jb++) {
    const uint8_t* bp = bpack + jb * kq * 128;
    __m512i c[kX64Mr][2];
    for (int r = 0; r < kX64Mr; r++) {
      c[r][0] = _mm512_setzero_si512();
      c[r][1] = _mm512_setzero_si512();
    }
    const uint8_t* ap = apanel;
    for (int64_t q = 0; q < kq; q++) {
      const __m512i b0 = _mm512_loadu_si512(bp);
      const __m512i b1 = _mm512_loadu_si512(bp + 64);
      for (int r = 0; r < kX64Mr; r++) {
        const __m512i av = _mm512_set1_epi32(static_cast<int>(Load32(ap + 4 * r)));
        c[r][0] = _mm512_dpbusd_epi32(c[r][0], b0, av);
        c[r][1] = _mm512_dpbusd_epi32(c[r][1], b1, av);
      }
      bp += 128;
      ap += 32;
    }
    const __m512i f0 =
        _mm512_slli_epi32(_mm512_loadu_si512(colsum + jb * kX64Nr), 7);
    const __m512i f1 =
        _mm512_slli_epi32(_mm512_loadu_si512(colsum + jb * kX64Nr + 16), 7);
    for (int r = 0; r < kX64Mr; r++) {
      _mm512_storeu_si512(tmp + r * p.npad + jb * kX64Nr,
                          _mm512_add_epi32(c[r][0], f0));
      _mm512_storeu_si512(tmp + r * p.npad + jb * kX64Nr + 16,
                          _mm512_add_epi32(c[r][1], f1));
    }
  }
}

void PackAX64(uint8_t* out, const Array& a, int64_t i0, int64_t rows,
              int64_t ai, int64_t ak, int64_t k0, int64_t kn,
              const GemmPack& p) {
  const uint8_t* src = static_cast<const uint8_t*>(a.data);
  memset(out, 0x80, p.kpad * kX64Mr);  // padding: A = 0 -> 0x80 (unused)
  for (int64_t r = 0; r < rows; r++) {
    const int64_t row = a.base + ai * (i0 + r) + ak * k0;
    uint8_t* o = out + 4 * r;
    if (ak == 1) {
      const uint8_t* s = src + row;
      int64_t k = 0;
      for (; k + 4 <= kn; k += 4) {
        uint32_t v = Load32(s + k) ^ 0x80808080u;
        memcpy(o + (k / 4) * 32, &v, 4);
      }
      for (; k < kn; k++) o[(k / 4) * 32 + (k & 3)] = s[k] ^ 0x80;
    } else {
      for (int64_t k = 0; k < kn; k++) {
        o[(k / 4) * 32 + (k & 3)] = src[row + ak * k] ^ 0x80;
      }
    }
  }
}

void PackBX64(uint8_t* out, int32_t* colsum, const Array& b, int64_t n,
              int64_t bk, int64_t bj, int64_t k0, int64_t kn,
              const GemmPack& p) {
  const uint8_t* src = static_cast<const uint8_t*>(b.data);
  const int64_t kq = p.kpad / 4;
  memset(out, 0, p.npad * p.kpad);
  memset(colsum, 0, p.npad * 4);
  for (int64_t j = 0; j < n; j++) {
    const int64_t col = b.base + bj * j + bk * k0;
    uint8_t* o = out + (j / kX64Nr) * kq * 128 + (j % kX64Nr) * 4;
    int32_t sum = 0;
    if (bk == 1) {
      const uint8_t* s = src + col;
      int64_t k = 0;
      for (; k + 4 <= kn; k += 4) {
        memcpy(o + (k / 4) * 128, s + k, 4);
        sum += s[k] + s[k + 1] + s[k + 2] + s[k + 3];
      }
      for (; k < kn; k++) {
        o[(k / 4) * 128 + (k & 3)] = s[k];
        sum += s[k];
      }
    } else {
      for (int64_t k = 0; k < kn; k++) {
        const uint8_t v = src[col + bk * k];
        o[(k / 4) * 128 + (k & 3)] = v;
        sum += v;
      }
    }
    colsum[j] = sum;
  }
}

// Byte dot product: VPDPBUSD with b moved to signed (b - 128), four
// accumulators of 64 bytes; a * b = a * (b - 128) + 128 a, and VPSADBW sums
// a. A lane gains at most 4 * 255 * 128 per step, so 8192 steps stay inside
// int32 before they are widened.
RN_AVX512 uint64_t DotX64U8(const uint8_t* a, const uint8_t* b, int64_t n) {
  const __m512i bias = _mm512_set1_epi8(static_cast<char>(0x80));
  const __m512i zero = _mm512_setzero_si512();
  __m512i tot = zero, suma = zero;
  int64_t i = 0;
  while (n - i >= 64) {
    __m512i c0 = zero, c1 = zero, c2 = zero, c3 = zero;
    int64_t steps = (n - i) / 256;
    if (steps > 8192) steps = 8192;
    const int64_t lim = i + steps * 256;
    for (; i < lim; i += 256) {
      const __m512i a0 = _mm512_loadu_si512(a + i);
      const __m512i a1 = _mm512_loadu_si512(a + i + 64);
      const __m512i a2 = _mm512_loadu_si512(a + i + 128);
      const __m512i a3 = _mm512_loadu_si512(a + i + 192);
      c0 = _mm512_dpbusd_epi32(c0, a0, _mm512_xor_si512(_mm512_loadu_si512(b + i), bias));
      c1 = _mm512_dpbusd_epi32(c1, a1, _mm512_xor_si512(_mm512_loadu_si512(b + i + 64), bias));
      c2 = _mm512_dpbusd_epi32(c2, a2, _mm512_xor_si512(_mm512_loadu_si512(b + i + 128), bias));
      c3 = _mm512_dpbusd_epi32(c3, a3, _mm512_xor_si512(_mm512_loadu_si512(b + i + 192), bias));
      suma = _mm512_add_epi64(suma, _mm512_add_epi64(
          _mm512_add_epi64(_mm512_sad_epu8(a0, zero), _mm512_sad_epu8(a1, zero)),
          _mm512_add_epi64(_mm512_sad_epu8(a2, zero), _mm512_sad_epu8(a3, zero))));
    }
    if (steps == 0) {
      for (; i + 64 <= n; i += 64) {
        const __m512i a0 = _mm512_loadu_si512(a + i);
        c0 = _mm512_dpbusd_epi32(c0, a0, _mm512_xor_si512(_mm512_loadu_si512(b + i), bias));
        suma = _mm512_add_epi64(suma, _mm512_sad_epu8(a0, zero));
      }
    }
    const __m512i cs[4] = {c0, c1, c2, c3};
    for (int q = 0; q < 4; q++) {
      tot = _mm512_add_epi64(tot, _mm512_cvtepi32_epi64(_mm512_castsi512_si256(cs[q])));
      tot = _mm512_add_epi64(tot, _mm512_cvtepi32_epi64(_mm512_extracti64x4_epi64(cs[q], 1)));
    }
  }
  uint64_t s = static_cast<uint64_t>(_mm512_reduce_add_epi64(tot)) +
               (static_cast<uint64_t>(_mm512_reduce_add_epi64(suma)) << 7);
  for (; i < n; i++) s += static_cast<uint64_t>(a[i]) * b[i];
  return s;
}
#endif  // RAYA_NEST_X64

// ===========================================================================
// arm64: NEON dot products (FEAT_DotProd), USDOT and UMMLA (FEAT_I8MM).

#if defined(RAYA_NEST_ARM64)

#define RN_DOT __attribute__((target("dotprod")))
#define RN_I8MM __attribute__((target("dotprod,i8mm")))

// uint8 taps: UDOT by lane. Register r of block s holds outputs
// 16 s + r + 4 m; ST4 interleaves them back.
template <int NB>
RN_DOT void CorrNeonU8(int32_t* acc, int64_t o_begin, int64_t nblocks,
                       const CorrArgs& g) {
  constexpr int64_t kBlock = 16 * NB;
  for (int64_t bi = 0; bi < nblocks; bi++) {
    const int64_t o0 = o_begin + bi * kBlock;
    int64_t ulo, uhi;
    TapRange(g, o0, kBlock, &ulo, &uhi);
    uint32x4_t a[NB][4];
    for (int s = 0; s < NB; s++) {
      for (int r = 0; r < 4; r++) a[s][r] = vdupq_n_u32(0);
    }
    for (int64_t ty = 0; ty < g.kh; ty++) {
      const uint8_t* xr = g.xrows[ty] + o0;
      const uint8_t* wr = static_cast<const uint8_t*>(g.w) + ty * g.txp;
      int64_t u = ulo;
      for (; u + 16 <= uhi; u += 16) {
        const uint8x16_t w = vld1q_u8(wr + u);
#define RN_GROUP(G)                                                          \
  for (int s = 0; s < NB; s++) {                                             \
    const uint8_t* xs = xr + 16 * s + u + 4 * (G);                           \
    a[s][0] = vdotq_laneq_u32(a[s][0], vld1q_u8(xs + 0), w, G);              \
    a[s][1] = vdotq_laneq_u32(a[s][1], vld1q_u8(xs + 1), w, G);              \
    a[s][2] = vdotq_laneq_u32(a[s][2], vld1q_u8(xs + 2), w, G);              \
    a[s][3] = vdotq_laneq_u32(a[s][3], vld1q_u8(xs + 3), w, G);              \
  }
        RN_GROUP(0)
        RN_GROUP(1)
        RN_GROUP(2)
        RN_GROUP(3)
#undef RN_GROUP
      }
      for (; u < uhi; u += 4) {
        const uint8x16_t w = vreinterpretq_u8_u32(vdupq_n_u32(Load32(wr + u)));
        for (int s = 0; s < NB; s++) {
          const uint8_t* xs = xr + 16 * s + u;
          a[s][0] = vdotq_u32(a[s][0], vld1q_u8(xs + 0), w);
          a[s][1] = vdotq_u32(a[s][1], vld1q_u8(xs + 1), w);
          a[s][2] = vdotq_u32(a[s][2], vld1q_u8(xs + 2), w);
          a[s][3] = vdotq_u32(a[s][3], vld1q_u8(xs + 3), w);
        }
      }
    }
    uint32_t* out = reinterpret_cast<uint32_t*>(acc + (o0 - o_begin));
    for (int s = 0; s < NB; s++) {
      uint32x4x4_t t = {{a[s][0], a[s][1], a[s][2], a[s][3]}};
      vst4q_u32(out + 16 * s, t);
    }
  }
}

// Signed taps (int8/int16): w = low byte (unsigned) + 256 * high byte
// (signed). UDOT for the low bytes, USDOT for the high bytes.
template <int NB>
RN_I8MM void CorrNeonSplit(int32_t* acc, int64_t o_begin, int64_t nblocks,
                           const CorrArgs& g) {
  constexpr int64_t kBlock = 16 * NB;
  const uint8_t* wlo = static_cast<const uint8_t*>(g.w);
  const int8_t* whi = reinterpret_cast<const int8_t*>(wlo + g.kh * g.txp);
  for (int64_t bi = 0; bi < nblocks; bi++) {
    const int64_t o0 = o_begin + bi * kBlock;
    int64_t ulo, uhi;
    TapRange(g, o0, kBlock, &ulo, &uhi);
    uint32x4_t l[NB][4];
    int32x4_t h[NB][4];
    for (int s = 0; s < NB; s++) {
      for (int r = 0; r < 4; r++) {
        l[s][r] = vdupq_n_u32(0);
        h[s][r] = vdupq_n_s32(0);
      }
    }
    for (int64_t ty = 0; ty < g.kh; ty++) {
      const uint8_t* xr = g.xrows[ty] + o0;
      const uint8_t* wl = wlo + ty * g.txp;
      const int8_t* wh = whi + ty * g.txp;
      int64_t u = ulo;
      for (; u + 16 <= uhi; u += 16) {
        const uint8x16_t vl = vld1q_u8(wl + u);
        const int8x16_t vh = vld1q_s8(wh + u);
#define RN_GROUP(G)                                                          \
  for (int s = 0; s < NB; s++) {                                             \
    const uint8_t* xs = xr + 16 * s + u + 4 * (G);                           \
    for (int r = 0; r < 4; r++) {                                            \
      const uint8x16_t xv = vld1q_u8(xs + r);                                \
      l[s][r] = vdotq_laneq_u32(l[s][r], xv, vl, G);                         \
      h[s][r] = vusdotq_laneq_s32(h[s][r], xv, vh, G);                       \
    }                                                                        \
  }
        RN_GROUP(0)
        RN_GROUP(1)
        RN_GROUP(2)
        RN_GROUP(3)
#undef RN_GROUP
      }
      for (; u < uhi; u += 4) {
        const uint8x16_t vl = vreinterpretq_u8_u32(vdupq_n_u32(Load32(wl + u)));
        const int8x16_t vh = vreinterpretq_s8_u32(vdupq_n_u32(Load32(wh + u)));
        for (int s = 0; s < NB; s++) {
          const uint8_t* xs = xr + 16 * s + u;
          for (int r = 0; r < 4; r++) {
            const uint8x16_t xv = vld1q_u8(xs + r);
            l[s][r] = vdotq_u32(l[s][r], xv, vl);
            h[s][r] = vusdotq_s32(h[s][r], xv, vh);
          }
        }
      }
    }
    int32_t* out = acc + (o0 - o_begin);
    for (int s = 0; s < NB; s++) {
      int32x4x4_t t;
      t.val[0] = vaddq_s32(vreinterpretq_s32_u32(l[s][0]), vshlq_n_s32(h[s][0], 8));
      t.val[1] = vaddq_s32(vreinterpretq_s32_u32(l[s][1]), vshlq_n_s32(h[s][1], 8));
      t.val[2] = vaddq_s32(vreinterpretq_s32_u32(l[s][2]), vshlq_n_s32(h[s][2], 8));
      t.val[3] = vaddq_s32(vreinterpretq_s32_u32(l[s][3]), vshlq_n_s32(h[s][3], 8));
      vst4q_s32(out + 16 * s, t);
    }
  }
}

// Byte dot products: UDOT / SDOT into eight 32-bit accumulators, widened
// every 8192 steps (a lane gains at most 4 * 255 * 255 per step).
template <bool kSigned>
RN_DOT uint64_t DotNeon(const uint8_t* a, const uint8_t* b, int64_t n) {
  uint64x2_t tu = vdupq_n_u64(0);
  int64x2_t ts = vdupq_n_s64(0);
  int64_t i = 0;
  while (n - i >= 16) {
    uint32x4_t u[8];
    int32x4_t v[8];
    for (int q = 0; q < 8; q++) {
      u[q] = vdupq_n_u32(0);
      v[q] = vdupq_n_s32(0);
    }
    int64_t steps = (n - i) / 128;
    if (steps > 8192) steps = 8192;
    const int64_t lim = i + steps * 128;
    for (; i < lim; i += 128) {
      for (int q = 0; q < 8; q++) {
        if (kSigned) {
          v[q] = vdotq_s32(v[q], vld1q_s8(reinterpret_cast<const int8_t*>(a + i + 16 * q)),
                           vld1q_s8(reinterpret_cast<const int8_t*>(b + i + 16 * q)));
        } else {
          u[q] = vdotq_u32(u[q], vld1q_u8(a + i + 16 * q), vld1q_u8(b + i + 16 * q));
        }
      }
    }
    if (steps == 0) {
      for (; i + 16 <= n; i += 16) {
        if (kSigned) {
          v[0] = vdotq_s32(v[0], vld1q_s8(reinterpret_cast<const int8_t*>(a + i)),
                           vld1q_s8(reinterpret_cast<const int8_t*>(b + i)));
        } else {
          u[0] = vdotq_u32(u[0], vld1q_u8(a + i), vld1q_u8(b + i));
        }
      }
    }
    for (int q = 0; q < 8; q++) {
      if (kSigned) {
        ts = vpadalq_s32(ts, v[q]);
      } else {
        tu = vpadalq_u32(tu, u[q]);
      }
    }
  }
  uint64_t s = kSigned ? static_cast<uint64_t>(vgetq_lane_s64(ts, 0) + vgetq_lane_s64(ts, 1))
                       : vgetq_lane_u64(tu, 0) + vgetq_lane_u64(tu, 1);
  for (; i < n; i++) {
    if (kSigned) {
      s += static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(a[i])) *
                                 static_cast<int8_t>(b[i]));
    } else {
      s += static_cast<uint64_t>(a[i]) * b[i];
    }
  }
  return s;
}

#if defined(RAYA_NEST_SVE)
// SVE, 256-bit vectors (Graviton3): the NEON layouts at twice the width.
// Register r of block s holds outputs 32 s + r + 4 m (m < 8); ST4W
// interleaves them back. Indexed dot products pick the tap group inside
// each 128-bit segment, so the taps are loaded replicated (LD1RQB).
#define RN_SVE __attribute__((target("sve")))
#define RN_SVE_I8MM __attribute__((target("sve,i8mm")))

RN_SVE void CorrSveU8(int32_t* acc, int64_t o_begin, int64_t nblocks,
                      const CorrArgs& g) {
  constexpr int64_t kBlock = 64;
  const svbool_t pt = svptrue_b8();
  const svbool_t pw = svptrue_b32();
  for (int64_t bi = 0; bi < nblocks; bi++) {
    const int64_t o0 = o_begin + bi * kBlock;
    int64_t ulo, uhi;
    TapRange(g, o0, kBlock, &ulo, &uhi);
    svuint32_t a0 = svdup_u32(0), a1 = svdup_u32(0), a2 = svdup_u32(0), a3 = svdup_u32(0);
    svuint32_t b0 = svdup_u32(0), b1 = svdup_u32(0), b2 = svdup_u32(0), b3 = svdup_u32(0);
    for (int64_t ty = 0; ty < g.kh; ty++) {
      const uint8_t* xr = g.xrows[ty] + o0;
      const uint8_t* wr = static_cast<const uint8_t*>(g.w) + ty * g.txp;
      int64_t u = ulo;
      for (; u + 16 <= uhi; u += 16) {
        const svuint8_t w = svld1rq_u8(pt, wr + u);
#define RN_GROUP(G)                                              \
  {                                                              \
    const uint8_t* xs = xr + u + 4 * (G);                        \
    a0 = svdot_lane_u32(a0, svld1_u8(pt, xs + 0), w, G);         \
    a1 = svdot_lane_u32(a1, svld1_u8(pt, xs + 1), w, G);         \
    a2 = svdot_lane_u32(a2, svld1_u8(pt, xs + 2), w, G);         \
    a3 = svdot_lane_u32(a3, svld1_u8(pt, xs + 3), w, G);         \
    b0 = svdot_lane_u32(b0, svld1_u8(pt, xs + 32), w, G);        \
    b1 = svdot_lane_u32(b1, svld1_u8(pt, xs + 33), w, G);        \
    b2 = svdot_lane_u32(b2, svld1_u8(pt, xs + 34), w, G);        \
    b3 = svdot_lane_u32(b3, svld1_u8(pt, xs + 35), w, G);        \
  }
        RN_GROUP(0)
        RN_GROUP(1)
        RN_GROUP(2)
        RN_GROUP(3)
#undef RN_GROUP
      }
      for (; u < uhi; u += 4) {
        const svuint8_t w = svreinterpret_u8_u32(svdup_u32(Load32(wr + u)));
        const uint8_t* xs = xr + u;
        a0 = svdot_u32(a0, svld1_u8(pt, xs + 0), w);
        a1 = svdot_u32(a1, svld1_u8(pt, xs + 1), w);
        a2 = svdot_u32(a2, svld1_u8(pt, xs + 2), w);
        a3 = svdot_u32(a3, svld1_u8(pt, xs + 3), w);
        b0 = svdot_u32(b0, svld1_u8(pt, xs + 32), w);
        b1 = svdot_u32(b1, svld1_u8(pt, xs + 33), w);
        b2 = svdot_u32(b2, svld1_u8(pt, xs + 34), w);
        b3 = svdot_u32(b3, svld1_u8(pt, xs + 35), w);
      }
    }
    uint32_t* out = reinterpret_cast<uint32_t*>(acc + (o0 - o_begin));
    svst4_u32(pw, out, svcreate4_u32(a0, a1, a2, a3));
    svst4_u32(pw, out + 32, svcreate4_u32(b0, b1, b2, b3));
  }
}

RN_SVE_I8MM void CorrSveSplit(int32_t* acc, int64_t o_begin, int64_t nblocks,
                              const CorrArgs& g) {
  constexpr int64_t kBlock = 64;
  const svbool_t pt = svptrue_b8();
  const svbool_t pw = svptrue_b32();
  const uint8_t* wlo = static_cast<const uint8_t*>(g.w);
  const int8_t* whi = reinterpret_cast<const int8_t*>(wlo + g.kh * g.txp);
  for (int64_t bi = 0; bi < nblocks; bi++) {
    const int64_t o0 = o_begin + bi * kBlock;
    int64_t ulo, uhi;
    TapRange(g, o0, kBlock, &ulo, &uhi);
    svuint32_t l0 = svdup_u32(0), l1 = svdup_u32(0), l2 = svdup_u32(0), l3 = svdup_u32(0);
    svuint32_t m0 = svdup_u32(0), m1 = svdup_u32(0), m2 = svdup_u32(0), m3 = svdup_u32(0);
    svint32_t h0 = svdup_s32(0), h1 = svdup_s32(0), h2 = svdup_s32(0), h3 = svdup_s32(0);
    svint32_t k0 = svdup_s32(0), k1 = svdup_s32(0), k2 = svdup_s32(0), k3 = svdup_s32(0);
    for (int64_t ty = 0; ty < g.kh; ty++) {
      const uint8_t* xr = g.xrows[ty] + o0;
      const uint8_t* wl = wlo + ty * g.txp;
      const int8_t* wh = whi + ty * g.txp;
      int64_t u = ulo;
      for (; u + 16 <= uhi; u += 16) {
        const svuint8_t vl = svld1rq_u8(pt, wl + u);
        const svint8_t vh = svld1rq_s8(pt, wh + u);
#define RN_GROUP(G)                                                      \
  {                                                                      \
    const uint8_t* xs = xr + u + 4 * (G);                                \
    svuint8_t x;                                                         \
    x = svld1_u8(pt, xs + 0);                                            \
    l0 = svdot_lane_u32(l0, x, vl, G);                                   \
    h0 = svusdot_lane_s32(h0, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 1);                                            \
    l1 = svdot_lane_u32(l1, x, vl, G);                                   \
    h1 = svusdot_lane_s32(h1, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 2);                                            \
    l2 = svdot_lane_u32(l2, x, vl, G);                                   \
    h2 = svusdot_lane_s32(h2, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 3);                                            \
    l3 = svdot_lane_u32(l3, x, vl, G);                                   \
    h3 = svusdot_lane_s32(h3, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 32);                                           \
    m0 = svdot_lane_u32(m0, x, vl, G);                                   \
    k0 = svusdot_lane_s32(k0, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 33);                                           \
    m1 = svdot_lane_u32(m1, x, vl, G);                                   \
    k1 = svusdot_lane_s32(k1, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 34);                                           \
    m2 = svdot_lane_u32(m2, x, vl, G);                                   \
    k2 = svusdot_lane_s32(k2, x, vh, G);                                 \
    x = svld1_u8(pt, xs + 35);                                           \
    m3 = svdot_lane_u32(m3, x, vl, G);                                   \
    k3 = svusdot_lane_s32(k3, x, vh, G);                                 \
  }
        RN_GROUP(0)
        RN_GROUP(1)
        RN_GROUP(2)
        RN_GROUP(3)
#undef RN_GROUP
      }
      for (; u < uhi; u += 4) {
        const svuint8_t vl = svreinterpret_u8_u32(svdup_u32(Load32(wl + u)));
        const svint8_t vh = svreinterpret_s8_u32(svdup_u32(Load32(wh + u)));
        const uint8_t* xs = xr + u;
        svuint8_t x;
        x = svld1_u8(pt, xs + 0);
        l0 = svdot_u32(l0, x, vl);
        h0 = svusdot_s32(h0, x, vh);
        x = svld1_u8(pt, xs + 1);
        l1 = svdot_u32(l1, x, vl);
        h1 = svusdot_s32(h1, x, vh);
        x = svld1_u8(pt, xs + 2);
        l2 = svdot_u32(l2, x, vl);
        h2 = svusdot_s32(h2, x, vh);
        x = svld1_u8(pt, xs + 3);
        l3 = svdot_u32(l3, x, vl);
        h3 = svusdot_s32(h3, x, vh);
        x = svld1_u8(pt, xs + 32);
        m0 = svdot_u32(m0, x, vl);
        k0 = svusdot_s32(k0, x, vh);
        x = svld1_u8(pt, xs + 33);
        m1 = svdot_u32(m1, x, vl);
        k1 = svusdot_s32(k1, x, vh);
        x = svld1_u8(pt, xs + 34);
        m2 = svdot_u32(m2, x, vl);
        k2 = svusdot_s32(k2, x, vh);
        x = svld1_u8(pt, xs + 35);
        m3 = svdot_u32(m3, x, vl);
        k3 = svusdot_s32(k3, x, vh);
      }
    }
#define RN_JOIN(L, H) svadd_s32_x(pw, svreinterpret_s32_u32(L), svlsl_n_s32_x(pw, H, 8))
    int32_t* out = acc + (o0 - o_begin);
    svst4_s32(pw, out, svcreate4_s32(RN_JOIN(l0, h0), RN_JOIN(l1, h1), RN_JOIN(l2, h2), RN_JOIN(l3, h3)));
    svst4_s32(pw, out + 32, svcreate4_s32(RN_JOIN(m0, k0), RN_JOIN(m1, k1), RN_JOIN(m2, k2), RN_JOIN(m3, k3)));
#undef RN_JOIN
  }
}

// Byte dot product with SVE dot products, any vector length; a predicated
// tail. Widened every 8192 steps like the NEON one.
template <bool kSigned>
RN_SVE uint64_t DotSve(const uint8_t* a, const uint8_t* b, int64_t n) {
  const svbool_t pt = svptrue_b8();
  const svbool_t pd = svptrue_b64();
  const int64_t vl = static_cast<int64_t>(svcntb());
  svuint64_t tu = svdup_u64(0);
  svint64_t ts = svdup_s64(0);
  int64_t i = 0;
  while (i < n) {
    svuint32_t u0 = svdup_u32(0), u1 = svdup_u32(0), u2 = svdup_u32(0), u3 = svdup_u32(0);
    svint32_t v0 = svdup_s32(0), v1 = svdup_s32(0), v2 = svdup_s32(0), v3 = svdup_s32(0);
    int64_t steps = (n - i) / (4 * vl);
    if (steps > 8192) steps = 8192;
    const int64_t lim = i + steps * 4 * vl;
    for (; i < lim; i += 4 * vl) {
      if (kSigned) {
        const int8_t* p = reinterpret_cast<const int8_t*>(a + i);
        const int8_t* q = reinterpret_cast<const int8_t*>(b + i);
        v0 = svdot_s32(v0, svld1_s8(pt, p), svld1_s8(pt, q));
        v1 = svdot_s32(v1, svld1_s8(pt, p + vl), svld1_s8(pt, q + vl));
        v2 = svdot_s32(v2, svld1_s8(pt, p + 2 * vl), svld1_s8(pt, q + 2 * vl));
        v3 = svdot_s32(v3, svld1_s8(pt, p + 3 * vl), svld1_s8(pt, q + 3 * vl));
      } else {
        u0 = svdot_u32(u0, svld1_u8(pt, a + i), svld1_u8(pt, b + i));
        u1 = svdot_u32(u1, svld1_u8(pt, a + i + vl), svld1_u8(pt, b + i + vl));
        u2 = svdot_u32(u2, svld1_u8(pt, a + i + 2 * vl), svld1_u8(pt, b + i + 2 * vl));
        u3 = svdot_u32(u3, svld1_u8(pt, a + i + 3 * vl), svld1_u8(pt, b + i + 3 * vl));
      }
    }
    if (steps == 0) {
      // The rest, under a predicate (inactive lanes load as zero).
      for (; i < n; i += vl) {
        const svbool_t pg = svwhilelt_b8_s64(i, n);
        if (kSigned) {
          v0 = svdot_s32(v0, svld1_s8(pg, reinterpret_cast<const int8_t*>(a + i)),
                         svld1_s8(pg, reinterpret_cast<const int8_t*>(b + i)));
        } else {
          u0 = svdot_u32(u0, svld1_u8(pg, a + i), svld1_u8(pg, b + i));
        }
      }
    }
    if (kSigned) {
      ts = svadd_s64_x(pd, ts, svadd_s64_x(pd, svunpklo_s64(v0), svunpkhi_s64(v0)));
      ts = svadd_s64_x(pd, ts, svadd_s64_x(pd, svunpklo_s64(v1), svunpkhi_s64(v1)));
      ts = svadd_s64_x(pd, ts, svadd_s64_x(pd, svunpklo_s64(v2), svunpkhi_s64(v2)));
      ts = svadd_s64_x(pd, ts, svadd_s64_x(pd, svunpklo_s64(v3), svunpkhi_s64(v3)));
    } else {
      tu = svadd_u64_x(pd, tu, svadd_u64_x(pd, svunpklo_u64(u0), svunpkhi_u64(u0)));
      tu = svadd_u64_x(pd, tu, svadd_u64_x(pd, svunpklo_u64(u1), svunpkhi_u64(u1)));
      tu = svadd_u64_x(pd, tu, svadd_u64_x(pd, svunpklo_u64(u2), svunpkhi_u64(u2)));
      tu = svadd_u64_x(pd, tu, svadd_u64_x(pd, svunpklo_u64(u3), svunpkhi_u64(u3)));
    }
  }
  return kSigned ? static_cast<uint64_t>(svaddv_s64(pd, ts)) : svaddv_u64(pd, tu);
}
#endif  // RAYA_NEST_SVE

// GEMM with UMMLA: 8 x 8 outputs per step, 16 accumulators of 2 x 2.
// A panel [k/8][4 row pairs][row 2p: 8 bytes, row 2p+1: 8 bytes];
// B pack [n/8][k/8][4 column pairs][col 2q: 8 bytes, col 2q+1: 8 bytes].
constexpr int64_t kArmMr = 8;
constexpr int64_t kArmNr = 8;

RN_I8MM void GemmNeonMmla(int32_t* tmp, const uint8_t* apanel,
                          const uint8_t* bpack, const int32_t* colsum,
                          const GemmPack& p) {
  (void)colsum;
  const int64_t kb = p.kpad / 8;
  for (int64_t jb = 0; jb < p.npad / kArmNr; jb++) {
    const uint8_t* bp = bpack + jb * kb * 64;
    const uint8_t* ap = apanel;
    uint32x4_t c[4][4];
    for (int i = 0; i < 4; i++) {
      for (int j = 0; j < 4; j++) c[i][j] = vdupq_n_u32(0);
    }
    for (int64_t k = 0; k < kb; k++) {
      const uint8x16_t a0 = vld1q_u8(ap), a1 = vld1q_u8(ap + 16),
                       a2 = vld1q_u8(ap + 32), a3 = vld1q_u8(ap + 48);
      const uint8x16_t b0 = vld1q_u8(bp), b1 = vld1q_u8(bp + 16),
                       b2 = vld1q_u8(bp + 32), b3 = vld1q_u8(bp + 48);
      c[0][0] = vmmlaq_u32(c[0][0], a0, b0);
      c[0][1] = vmmlaq_u32(c[0][1], a0, b1);
      c[0][2] = vmmlaq_u32(c[0][2], a0, b2);
      c[0][3] = vmmlaq_u32(c[0][3], a0, b3);
      c[1][0] = vmmlaq_u32(c[1][0], a1, b0);
      c[1][1] = vmmlaq_u32(c[1][1], a1, b1);
      c[1][2] = vmmlaq_u32(c[1][2], a1, b2);
      c[1][3] = vmmlaq_u32(c[1][3], a1, b3);
      c[2][0] = vmmlaq_u32(c[2][0], a2, b0);
      c[2][1] = vmmlaq_u32(c[2][1], a2, b1);
      c[2][2] = vmmlaq_u32(c[2][2], a2, b2);
      c[2][3] = vmmlaq_u32(c[2][3], a2, b3);
      c[3][0] = vmmlaq_u32(c[3][0], a3, b0);
      c[3][1] = vmmlaq_u32(c[3][1], a3, b1);
      c[3][2] = vmmlaq_u32(c[3][2], a3, b2);
      c[3][3] = vmmlaq_u32(c[3][3], a3, b3);
      ap += 64;
      bp += 64;
    }
    for (int i = 0; i < 4; i++) {
      uint32_t* r0 = reinterpret_cast<uint32_t*>(tmp + (2 * i) * p.npad + jb * kArmNr);
      uint32_t* r1 = reinterpret_cast<uint32_t*>(tmp + (2 * i + 1) * p.npad + jb * kArmNr);
      const uint64x2_t q0 = vreinterpretq_u64_u32(c[i][0]);
      const uint64x2_t q1 = vreinterpretq_u64_u32(c[i][1]);
      const uint64x2_t q2 = vreinterpretq_u64_u32(c[i][2]);
      const uint64x2_t q3 = vreinterpretq_u64_u32(c[i][3]);
      vst1q_u32(r0, vreinterpretq_u32_u64(vzip1q_u64(q0, q1)));
      vst1q_u32(r0 + 4, vreinterpretq_u32_u64(vzip1q_u64(q2, q3)));
      vst1q_u32(r1, vreinterpretq_u32_u64(vzip2q_u64(q0, q1)));
      vst1q_u32(r1 + 4, vreinterpretq_u32_u64(vzip2q_u64(q2, q3)));
    }
  }
}

void PackAArm(uint8_t* out, const Array& a, int64_t i0, int64_t rows,
              int64_t ai, int64_t ak, int64_t k0, int64_t kn,
              const GemmPack& p) {
  const uint8_t* src = static_cast<const uint8_t*>(a.data);
  memset(out, 0, p.kpad * kArmMr);
  for (int64_t r = 0; r < rows; r++) {
    const int64_t row = a.base + ai * (i0 + r) + ak * k0;
    // Row r: pair r / 2, half r % 2.
    uint8_t* o = out + (r / 2) * 16 + (r % 2) * 8;
    if (ak == 1) {
      const uint8_t* s = src + row;
      int64_t k = 0;
      for (; k + 8 <= kn; k += 8) memcpy(o + (k / 8) * 64, s + k, 8);
      for (; k < kn; k++) o[(k / 8) * 64 + (k & 7)] = s[k];
    } else {
      for (int64_t k = 0; k < kn; k++) {
        o[(k / 8) * 64 + (k & 7)] = src[row + ak * k];
      }
    }
  }
}

void PackBArm(uint8_t* out, int32_t* colsum, const Array& b, int64_t n,
              int64_t bk, int64_t bj, int64_t k0, int64_t kn,
              const GemmPack& p) {
  (void)colsum;
  const uint8_t* src = static_cast<const uint8_t*>(b.data);
  const int64_t kb = p.kpad / 8;
  memset(out, 0, p.npad * p.kpad);
  if (bj == 1 && bk != 1) {
    // Row-major K x N: a block of 8 columns x 8 k is the 8 x 8 byte
    // transpose of 8 rows (column c's 8 k at c * 8).
    for (int64_t jb = 0; jb * kArmNr < n; jb++) {
      const int64_t cols = n - jb * kArmNr < kArmNr ? n - jb * kArmNr : kArmNr;
      uint8_t* o = out + jb * kb * 64;
      int64_t k = 0;
      if (cols == kArmNr) {
        for (; k + 8 <= kn; k += 8) {
          const uint8_t* s = src + b.base + bk * (k0 + k) + jb * kArmNr;
          uint8x8_t r[8];
          for (int q = 0; q < 8; q++) r[q] = vld1_u8(s + bk * q);
          const uint8x8x2_t t01 = vtrn_u8(r[0], r[1]), t23 = vtrn_u8(r[2], r[3]);
          const uint8x8x2_t t45 = vtrn_u8(r[4], r[5]), t67 = vtrn_u8(r[6], r[7]);
          const uint16x4x2_t u02 = vtrn_u16(vreinterpret_u16_u8(t01.val[0]), vreinterpret_u16_u8(t23.val[0]));
          const uint16x4x2_t u13 = vtrn_u16(vreinterpret_u16_u8(t01.val[1]), vreinterpret_u16_u8(t23.val[1]));
          const uint16x4x2_t u46 = vtrn_u16(vreinterpret_u16_u8(t45.val[0]), vreinterpret_u16_u8(t67.val[0]));
          const uint16x4x2_t u57 = vtrn_u16(vreinterpret_u16_u8(t45.val[1]), vreinterpret_u16_u8(t67.val[1]));
          const uint32x2x2_t v04 = vtrn_u32(vreinterpret_u32_u16(u02.val[0]), vreinterpret_u32_u16(u46.val[0]));
          const uint32x2x2_t v15 = vtrn_u32(vreinterpret_u32_u16(u13.val[0]), vreinterpret_u32_u16(u57.val[0]));
          const uint32x2x2_t v26 = vtrn_u32(vreinterpret_u32_u16(u02.val[1]), vreinterpret_u32_u16(u46.val[1]));
          const uint32x2x2_t v37 = vtrn_u32(vreinterpret_u32_u16(u13.val[1]), vreinterpret_u32_u16(u57.val[1]));
          uint8_t* ok = o + (k / 8) * 64;
          vst1_u8(ok + 0, vreinterpret_u8_u32(v04.val[0]));
          vst1_u8(ok + 8, vreinterpret_u8_u32(v15.val[0]));
          vst1_u8(ok + 16, vreinterpret_u8_u32(v26.val[0]));
          vst1_u8(ok + 24, vreinterpret_u8_u32(v37.val[0]));
          vst1_u8(ok + 32, vreinterpret_u8_u32(v04.val[1]));
          vst1_u8(ok + 40, vreinterpret_u8_u32(v15.val[1]));
          vst1_u8(ok + 48, vreinterpret_u8_u32(v26.val[1]));
          vst1_u8(ok + 56, vreinterpret_u8_u32(v37.val[1]));
        }
      }
      for (; k < kn; k++) {
        const uint8_t* s = src + b.base + bk * (k0 + k) + jb * kArmNr;
        uint8_t* ok = o + (k / 8) * 64 + (k & 7);
        for (int64_t c = 0; c < cols; c++) ok[(c / 2) * 16 + (c % 2) * 8] = s[c];
      }
    }
    return;
  }
  for (int64_t j = 0; j < n; j++) {
    const int64_t col = b.base + bj * j + bk * k0;
    uint8_t* o = out + (j / kArmNr) * kb * 64 + ((j % kArmNr) / 2) * 16 +
                 (j % 2) * 8;
    if (bk == 1) {
      const uint8_t* s = src + col;
      int64_t k = 0;
      for (; k + 8 <= kn; k += 8) memcpy(o + (k / 8) * 64, s + k, 8);
      for (; k < kn; k++) o[(k / 8) * 64 + (k & 7)] = s[k];
    } else {
      for (int64_t k = 0; k < kn; k++) {
        o[(k / 8) * 64 + (k & 7)] = src[col + bk * k];
      }
    }
  }
}

#endif  // RAYA_NEST_ARM64

#if defined(RAYA_NEST_X64)
void PackBX64Rows(uint8_t* out, int32_t* colsum, const Array& b, int64_t n,
                  int64_t bk, int64_t bj, int64_t k0, int64_t kn,
                  const GemmPack& p) {
  if (!(bj == 1 && bk != 1)) {
    PackBX64(out, colsum, b, n, bk, bj, k0, kn, p);
    return;
  }
  const uint8_t* src = static_cast<const uint8_t*>(b.data);
  const int64_t kq = p.kpad / 4;
  memset(out, 0, p.npad * p.kpad);
  memset(colsum, 0, p.npad * 4);
  for (int64_t k = 0; k < kn; k++) {
    const uint8_t* s = src + b.base + bk * (k0 + k);
    for (int64_t j = 0; j < n; j++) colsum[j] += s[j];
  }
  // Four rows at a time: 16 columns of 4 bytes from four 16-byte loads.
  static const uint8_t kZero[16] = {};
  for (int64_t k = 0; k < kn; k += 4) {
    const uint8_t* r[4];
    for (int q = 0; q < 4; q++) {
      r[q] = k + q < kn ? src + b.base + bk * (k0 + k + q) : nullptr;
    }
    uint8_t* o = out + (k / 4) * 128;
    int64_t j = 0;
    for (; j + 16 <= n; j += 16) {
      __m128i v[4];
      for (int q = 0; q < 4; q++) {
        v[q] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(r[q] != nullptr ? r[q] + j : kZero));
      }
      const __m128i ab0 = _mm_unpacklo_epi8(v[0], v[1]), ab1 = _mm_unpackhi_epi8(v[0], v[1]);
      const __m128i cd0 = _mm_unpacklo_epi8(v[2], v[3]), cd1 = _mm_unpackhi_epi8(v[2], v[3]);
      uint8_t* dst = o + (j / kX64Nr) * kq * 128 + (j % kX64Nr) * 4;
      _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_unpacklo_epi16(ab0, cd0));
      _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 16), _mm_unpackhi_epi16(ab0, cd0));
      _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 32), _mm_unpacklo_epi16(ab1, cd1));
      _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 48), _mm_unpackhi_epi16(ab1, cd1));
    }
    for (; j < n; j++) {
      uint8_t* dst = o + (j / kX64Nr) * kq * 128 + (j % kX64Nr) * 4;
      for (int q = 0; q < 4; q++) dst[q] = r[q] != nullptr ? r[q][j] : 0;
    }
  }
}

// AMX-INT8 (Sapphire Rapids): TDPBUUD multiplies unsigned bytes by unsigned
// bytes, 16 x 16 int32 outputs per tile from 16 x 64 bytes of A and 16 x 64
// bytes of B (four k per column). 32 x 32 outputs per step in four tiles.
// A panel: 32 rows x kpad bytes (kpad a multiple of 64); B: the x64 pack
// above, whose 128-byte rows hold 32 columns x 4 k (a tile is half a row).
constexpr int64_t kAmxMr = 32;

struct alignas(64) AmxTileConfig {
  uint8_t palette;
  uint8_t start_row;
  uint8_t reserved[14];
  uint16_t colsb[16];
  uint8_t rows[16];
};

__attribute__((target("amx-tile,amx-int8"))) void GemmX64Amx(
    int32_t* tmp, const uint8_t* apanel, const uint8_t* bpack,
    const int32_t* colsum, const GemmPack& p) {
  (void)colsum;
  AmxTileConfig cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.palette = 1;
  for (int t = 0; t < 8; t++) {
    cfg.colsb[t] = 64;
    cfg.rows[t] = 16;
  }
  _tile_loadconfig(&cfg);
  const int64_t kb = p.kpad / 64;
  const int64_t kq = p.kpad / 4;
  const int64_t ld = p.npad * 4;
  for (int64_t jb = 0; jb < p.npad / kX64Nr; jb++) {
    const uint8_t* bp = bpack + jb * kq * 128;
    _tile_zero(0);
    _tile_zero(1);
    _tile_zero(2);
    _tile_zero(3);
    for (int64_t k = 0; k < kb; k++) {
      _tile_loadd(4, apanel + k * 64, p.kpad);
      _tile_loadd(5, apanel + 16 * p.kpad + k * 64, p.kpad);
      _tile_loadd(6, bp + k * 16 * 128, 128);
      _tile_loadd(7, bp + k * 16 * 128 + 64, 128);
      _tile_dpbuud(0, 4, 6);
      _tile_dpbuud(1, 4, 7);
      _tile_dpbuud(2, 5, 6);
      _tile_dpbuud(3, 5, 7);
    }
    int32_t* t = tmp + jb * kX64Nr;
    _tile_stored(0, t, ld);
    _tile_stored(1, t + 16, ld);
    _tile_stored(2, t + 16 * p.npad, ld);
    _tile_stored(3, t + 16 * p.npad + 16, ld);
  }
  _tile_release();
}

void PackAAmx(uint8_t* out, const Array& a, int64_t i0, int64_t rows,
              int64_t ai, int64_t ak, int64_t k0, int64_t kn,
              const GemmPack& p) {
  const uint8_t* src = static_cast<const uint8_t*>(a.data);
  memset(out, 0, p.kpad * kAmxMr);
  for (int64_t r = 0; r < rows; r++) {
    const int64_t row = a.base + ai * (i0 + r) + ak * k0;
    uint8_t* o = out + r * p.kpad;
    if (ak == 1) {
      memcpy(o, src + row, kn);
    } else {
      for (int64_t k = 0; k < kn; k++) o[k] = src[row + ak * k];
    }
  }
}
#endif

// ===========================================================================
// CPU features.

int32_t g_isa_cap = -1;
bool g_widest = false;  // tests: the widest kernel at every size

Isa DetectIsa() {
#if defined(RAYA_NEST_X64)
  uint32_t a, b, c, d;
  __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
  if (a < 7) return kIsaNone;
  __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
  if ((c & (1u << 27)) == 0) return kIsaNone;  // OSXSAVE
  uint32_t xlo, xhi;
  __asm__ volatile("xgetbv" : "=a"(xlo), "=d"(xhi) : "c"(0));
  if ((xlo & 0xE6) != 0xE6) return kIsaNone;  // XMM, YMM, opmask, ZMM state
  __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0));
  const bool f = (b >> 16) & 1, bw = (b >> 30) & 1, vl = (b >> 31) & 1;
  const bool vnni = (c >> 11) & 1;
  if (!(f && bw && vl && vnni)) return kIsaNone;
  const bool amx = ((d >> 24) & 1) && ((d >> 25) & 1);  // AMX-TILE, AMX-INT8
#if defined(__linux__)
  // Linux hands out the tile data state on request (ARCH_REQ_XCOMP_PERM,
  // XFEATURE_XTILEDATA).
  if (amx && (xlo & (3u << 17)) == (3u << 17) &&
      syscall(SYS_arch_prctl, 0x1023, 18) == 0) {
    return kIsaX64Amx;
  }
#else
  (void)amx;
#endif
  return kIsaX64Vnni;
#elif defined(RAYA_NEST_ARM64)
#if defined(__linux__) || defined(__ANDROID__)
  const unsigned long hw = getauxval(AT_HWCAP);
  const unsigned long hw2 = getauxval(AT_HWCAP2);
  const bool dot = (hw & (1ul << 20)) != 0;    // HWCAP_ASIMDDP
  const bool i8mm = (hw2 & (1ul << 13)) != 0;  // HWCAP2_I8MM
  const bool sve = (hw & (1ul << 22)) != 0;    // HWCAP_SVE
  const bool svei8mm = (hw2 & (1ul << 9)) != 0;  // HWCAP2_SVEI8MM
  if (!dot) return kIsaNone;
  if (!i8mm) return kIsaArmDot;
  // The SVE kernels are laid out for 256-bit vectors (PR_SVE_GET_VL: the
  // vector length in bytes in the low 16 bits).
  if (sve && svei8mm && (prctl(51, 0, 0, 0, 0) & 0xFFFF) == 32) return kIsaArmSve;
  return kIsaArmI8mm;
#elif defined(__APPLE__)
  int v = 0;
  size_t len = sizeof(v);
  if (sysctlbyname("hw.optional.arm.FEAT_DotProd", &v, &len, nullptr, 0) != 0 ||
      v == 0) {
    return kIsaNone;
  }
  v = 0;
  len = sizeof(v);
  if (sysctlbyname("hw.optional.arm.FEAT_I8MM", &v, &len, nullptr, 0) == 0 &&
      v != 0) {
    return kIsaArmI8mm;
  }
  return kIsaArmDot;
#else
  return kIsaNone;
#endif
#else
  return kIsaNone;
#endif
}

// ===========================================================================
// Shapes.

// outputs: how many the nest computes. On Graviton3 the 256-bit SVE kernels
// win from a few thousand outputs; below that NEON's smaller blocks do.
const CorrKernel* PickCorr(Isa isa, Elem welem, bool poly, int64_t outputs) {
#if defined(RAYA_NEST_X64)
  static const CorrKernel kWssd = {CorrX64Wssd<4>, "x64-vnni-corr-vpdpwssd",
                                   128, 128, kPackI16, false};
  static const CorrKernel kBusd = {CorrX64Busd<2>, "x64-vnni-poly-vpdpbusd",
                                   128, 128, kPackU8, true};
  // Short rows: smaller blocks waste fewer lanes on taps that meet padding.
  static const CorrKernel kWssd1 = {CorrX64Wssd<1>, "x64-vnni-corr-vpdpwssd",
                                    32, 32, kPackI16, false};
  static const CorrKernel kBusd1 = {CorrX64Busd<1>, "x64-vnni-poly-vpdpbusd",
                                    64, 64, kPackU8, true};
  if (isa >= kIsaX64Vnni) {
    const bool small = outputs < 512 && !g_widest;
    if (poly && welem == kU8) return small ? &kBusd1 : &kBusd;
    return small ? &kWssd1 : &kWssd;
  }
#endif
#if defined(RAYA_NEST_ARM64)
  static const CorrKernel kU8Dot = {CorrNeonU8<2>, "arm64-udot-corr", 32, 32,
                                    kPackU8, false};
  static const CorrKernel kSplit = {CorrNeonSplit<2>, "arm64-udot-usdot-corr",
                                    32, 32, kPackSplit, false};
#if defined(RAYA_NEST_SVE)
  static const CorrKernel kSveU8 = {CorrSveU8, "arm64-sve256-udot-corr", 64, 64,
                                    kPackU8, false};
  static const CorrKernel kSveSplit = {CorrSveSplit, "arm64-sve256-udot-usdot-corr",
                                       64, 64, kPackSplit, false};
  if (isa == kIsaArmSve && (outputs >= 2048 || g_widest)) return welem == kU8 ? &kSveU8 : &kSveSplit;
#endif
  static const CorrKernel kU8Dot1 = {CorrNeonU8<1>, "arm64-udot-corr", 16, 16,
                                     kPackU8, false};
  static const CorrKernel kSplit1 = {CorrNeonSplit<1>, "arm64-udot-usdot-corr",
                                     16, 16, kPackSplit, false};
  const bool small = outputs < 512 && !g_widest;
  if (welem == kU8 && isa >= kIsaArmDot && isa < kIsaX64Vnni) return small ? &kU8Dot1 : &kU8Dot;
  if (welem != kU8 && isa >= kIsaArmI8mm && isa < kIsaX64Vnni) return small ? &kSplit1 : &kSplit;
#endif
  (void)isa;
  (void)welem;
  (void)poly;
  (void)outputs;
  return nullptr;
}

const GemmKernel* PickGemm(Isa isa) {
#if defined(RAYA_NEST_X64)
  static const GemmKernel kX64 = {GemmX64Busd, "x64-vnni-gemm-vpdpbusd", 8, 4,
                                  kX64Nr, true, PackAX64, PackBX64Rows};
  static const GemmKernel kAmx = {GemmX64Amx, "x64-amx-gemm-tdpbuud", kAmxMr, 64,
                                  kX64Nr, false, PackAAmx, PackBX64Rows};
  if (isa >= kIsaX64Amx) return &kAmx;
  if (isa >= kIsaX64Vnni) return &kX64;
#endif
#if defined(RAYA_NEST_ARM64)
  static const GemmKernel kArm = {GemmNeonMmla, "arm64-ummla-gemm", 8, 8, kArmNr,
                                  false, PackAArm, PackBArm};
  if (isa >= kIsaArmI8mm && isa < kIsaX64Vnni) return &kArm;
#endif
  (void)isa;
  return nullptr;
}

// Max |product| for weights of this type times uint8 data, and whether all
// products are >= 0.
int64_t MaxProduct(Elem welem, bool* nonneg) {
  *nonneg = welem == kU8;
  switch (welem) {
    case kU8:
      return 255 * 255;
    case kI8:
      return 128 * 255;
    case kI16:
      return 32768 * 255;
    default:
      return 0;
  }
}

bool Is64(Elem e) {
  return e == kU64 || e == kI64;
}

// Loop l reversed: counter c -> trip - 1 - c.
void FlipLoop(Nest* n, int l) {
  Array* arrs[3] = {&n->dst, &n->a, &n->b};
  for (Array* a : arrs) {
    a->base = WAdd(a->base, WMul(a->coef[l], n->trip[l] - 1));
    a->coef[l] = -a->coef[l];
  }
}

// --- CORR ------------------------------------------------------------------

struct CorrShape {
  const Array* w;
  const Array* x;
  int ox, oy, tx, ty;  // loop numbers, -1 if absent
};

bool RunCorr(const Nest& n, const CorrShape& s, Isa isa, const char** what) {
  const Array& w = *s.w;
  const Array& x = *s.x;
  const Elem welem = w.elem;
  if (x.elem != kU8 || !(welem == kU8 || welem == kI8 || welem == kI16)) {
    *what = "corr: element types";
    return false;
  }
  const int64_t outputs = n.trip[s.ox] * (s.oy >= 0 ? n.trip[s.oy] : 1);
  const CorrKernel* k = PickCorr(isa, welem, false, outputs);
  if (k == nullptr) {
    *what = "corr: no kernel for this CPU";
    return false;
  }
  const int64_t OX = n.trip[s.ox];
  const int64_t OY = s.oy >= 0 ? n.trip[s.oy] : 1;
  const int64_t TX = n.trip[s.tx];
  const int64_t KH = s.ty >= 0 ? n.trip[s.ty] : 1;
  const int64_t d_oy = s.oy >= 0 ? n.dst.coef[s.oy] : 0;
  const int64_t x_oy = s.oy >= 0 ? x.coef[s.oy] : 0;
  const int64_t x_ty = s.ty >= 0 ? x.coef[s.ty] : 0;
  const int64_t w_ty = s.ty >= 0 ? w.coef[s.ty] : 0;
  const int64_t w_tx = w.coef[s.tx];  // +1 or -1
  if (OY > 1 && (d_oy < 0 ? -d_oy : d_oy) < OX) {
    *what = "corr: output rows overlap";
    return false;
  }
  bool nonneg;
  const int64_t maxp = MaxProduct(welem, &nonneg);
  const int64_t txp = RoundUp(TX, 4);
  // 64-bit destinations: taps per pass so the int32 sums stay exact.
  int64_t chunk = txp;
  if (Is64(n.dst.elem)) {
    const int64_t limit = (nonneg ? 0xFFFFFFFFll : 0x7FFFFFFFll) / maxp;
    chunk = (limit / KH) & ~static_cast<int64_t>(3);
    if (chunk < 4) {
      *what = "corr: too many taps for exact 32-bit partial sums";
      return false;
    }
    if (chunk > txp) chunk = txp;
  }
  ArenaScope arena;
  size_t wbytes = k->pack == kPackI16 ? KH * txp * 2 : KH * txp * (k->pack == kPackSplit ? 2 : 1);
  void* wp = arena.Take(wbytes, /*zero=*/true);
  const uint8_t** xrows =
      static_cast<const uint8_t**>(arena.Take(KH * sizeof(uint8_t*)));
  const uint8_t** srows =
      static_cast<const uint8_t**>(arena.Take(KH * sizeof(uint8_t*)));
  int64_t* xoff = static_cast<int64_t*>(arena.Take(KH * 8));
  // The last blocks of a row read a zero-padded copy of x.
  const int64_t srow = RoundUp(k->block + txp + k->slack + 64, 64);
  uint8_t* sx = static_cast<uint8_t*>(arena.Take(KH * srow));
  constexpr int64_t kChunk = 4096;
  int32_t* acc = static_cast<int32_t*>(arena.Take((kChunk + 256) * 4));
  if (wp == nullptr || xrows == nullptr || srows == nullptr || xoff == nullptr ||
      sx == nullptr || acc == nullptr) {
    *what = "corr: out of memory";
    return false;
  }
  for (int64_t ty = 0; ty < KH; ty++) {
    for (int64_t tx = 0; tx < TX; tx++) {
      const int64_t ix = w.base + w_ty * ty + w_tx * tx;
      const int32_t v = static_cast<int32_t>(LoadElem(w.data, welem, ix));
      switch (k->pack) {
        case kPackU8:
          static_cast<uint8_t*>(wp)[ty * txp + tx] = static_cast<uint8_t>(v);
          break;
        case kPackSplit:
          static_cast<uint8_t*>(wp)[ty * txp + tx] = static_cast<uint8_t>(v & 0xFF);
          static_cast<int8_t*>(wp)[KH * txp + ty * txp + tx] =
              static_cast<int8_t>(v >> 8);
          break;
        case kPackI16:
          static_cast<int16_t*>(wp)[ty * txp + tx] = static_cast<int16_t>(v);
          break;
      }
    }
  }
  const uint8_t* xdata = static_cast<const uint8_t*>(x.data);
  const int64_t xlen = x.length;
  CorrArgs g;
  g.xrows = xrows;
  g.w = wp;
  g.wprefix = nullptr;
  g.kh = KH;
  g.txp = txp;
  g.restrict_taps = false;
  g.vlo = g.vhi = 0;
  const bool store = n.reduce;
  const bool unsigned_sum = nonneg;
  for (int64_t oy = 0; oy < OY; oy++) {
    int64_t max_off = 0;
    for (int64_t ty = 0; ty < KH; ty++) {
      const int64_t off = x.base + x_oy * oy + x_ty * ty;
      xrows[ty] = xdata + off;
      xoff[ty] = off;
      if (off > max_off) max_off = off;
    }
    // Blocks whose reads stay inside x.
    int64_t safe = xlen - max_off - txp - k->slack;
    int64_t nfull = safe < 0 ? 0 : safe / k->block + 1;
    if (nfull > OX / k->block) nfull = OX / k->block;
    const int64_t covered = nfull * k->block;
    DstRow d = {n.dst.data, n.dst.elem, n.dst.base + d_oy * oy};
    for (int64_t c0 = 0; c0 < covered; c0 += kChunk) {
      const int64_t cn = covered - c0 < kChunk ? covered - c0 : kChunk;
      for (int64_t u0 = 0; u0 < txp; u0 += chunk) {
        g.u_begin = u0;
        g.u_end = u0 + chunk < txp ? u0 + chunk : txp;
        k->fn(acc, c0, cn / k->block, g);
        DstRow dc = d;
        dc.index += c0;
        WriteRow(dc, acc, cn, store && u0 == 0, unsigned_sum);
      }
    }
    // The rest, a block at a time from zero-padded copies: a valid output's
    // reads are inside x (the range check), so inside the copy.
    for (int64_t o0 = covered; o0 < OX; o0 += k->block) {
      const int64_t cnt = OX - o0 < k->block ? OX - o0 : k->block;
      for (int64_t ty = 0; ty < KH; ty++) {
        uint8_t* r = sx + ty * srow;
        int64_t len = xlen - (xoff[ty] + o0);
        if (len > srow) len = srow;
        if (len < 0) len = 0;
        memcpy(r, xrows[ty] + o0, len);
        memset(r + len, 0, srow - len);
        srows[ty] = r;
      }
      g.xrows = srows;
      for (int64_t u0 = 0; u0 < txp; u0 += chunk) {
        g.u_begin = u0;
        g.u_end = u0 + chunk < txp ? u0 + chunk : txp;
        k->fn(acc, 0, 1, g);
        DstRow dc = d;
        dc.index += o0;
        WriteRow(dc, acc, cnt, store && u0 == 0, unsigned_sum);
      }
      g.xrows = xrows;
    }
  }
  *what = k->name;
  return true;
}

// --- POLY ------------------------------------------------------------------

// dst[d0 + p + q] += taps(p) * data(q): taps reversed, data zero-padded.
bool RunPoly(const Nest& n, const Array& tap, int lp, const Array& dat, int lq,
             Isa isa, const char** what) {
  if (dat.elem != kU8 || !(tap.elem == kU8 || tap.elem == kI8 || tap.elem == kI16)) {
    *what = "poly: element types";
    return false;
  }
  const CorrKernel* k = PickCorr(isa, tap.elem, true, n.trip[lp] + n.trip[lq] - 1);
  if (k == nullptr) {
    *what = "poly: no kernel for this CPU";
    return false;
  }
  const int64_t P = n.trip[lp], Q = n.trip[lq];
  const int64_t OX = P + Q - 1;
  const int64_t txp = RoundUp(P, 4);
  bool nonneg;
  const int64_t maxp = MaxProduct(tap.elem, &nonneg);
  int64_t chunk = txp;
  if (Is64(n.dst.elem)) {
    const int64_t limit = (nonneg ? 0xFFFFFFFFll : 0x7FFFFFFFll) / maxp;
    chunk = limit & ~static_cast<int64_t>(3);
    if (chunk < 4) {
      *what = "poly: too many taps";
      return false;
    }
    if (chunk > txp) chunk = txp;
  }
  ArenaScope arena;
  const int64_t nblocks = (OX + k->block - 1) / k->block;
  const int64_t xplen = nblocks * k->block + txp + k->slack + 64;
  uint8_t* xp = static_cast<uint8_t*>(arena.Take(xplen));
  size_t wbytes = k->pack == kPackI16 ? txp * 2 : txp * (k->pack == kPackSplit ? 2 : 1);
  void* wp = arena.Take(wbytes, /*zero=*/true);
  int64_t* wprefix = static_cast<int64_t*>(arena.Take((txp + 1) * 8));
  constexpr int64_t kChunk = 4096;
  int32_t* acc = static_cast<int32_t*>(arena.Take((kChunk + 256) * 4));
  if (xp == nullptr || wp == nullptr || wprefix == nullptr || acc == nullptr) {
    *what = "poly: out of memory";
    return false;
  }
  const uint8_t fill = k->x_shifted ? 0x80 : 0;
  memset(xp, fill, P - 1);
  memset(xp + P - 1 + Q, fill, xplen - (P - 1 + Q));
  const uint8_t* ds = static_cast<const uint8_t*>(dat.data) + dat.base;
  const int64_t dq = dat.coef[lq];
  uint8_t* xq = xp + P - 1;
  if (dq == 1 && fill == 0) {
    memcpy(xq, ds, Q);
  } else if (dq == 1) {
    for (int64_t q = 0; q < Q; q++) xq[q] = ds[q] ^ 0x80;
  } else {
    for (int64_t q = 0; q < Q; q++) xq[q] = ds[dq * q] ^ fill;
  }
  wprefix[0] = 0;
  const int64_t tc = tap.coef[lp];
  if (tap.elem == kU8 && k->pack == kPackU8 && (tc == 1 || tc == -1)) {
    // Byte taps, reversed: w[u] = taps(P - 1 - u).
    const uint8_t* ts = static_cast<const uint8_t*>(tap.data) + tap.base;
    uint8_t* w8 = static_cast<uint8_t*>(wp);
    if (tc == -1) {
      memcpy(w8, ts - (P - 1), P);
    } else {
      for (int64_t u = 0; u < P; u++) w8[u] = ts[P - 1 - u];
    }
    if (k->x_shifted) {
      for (int64_t u = 0; u < txp; u++) wprefix[u + 1] = wprefix[u] + w8[u];
    }
  } else {
  for (int64_t u = 0; u < txp; u++) {
    int32_t v = 0;
    if (u < P) {
      v = static_cast<int32_t>(
          LoadElem(tap.data, tap.elem, tap.base + tap.coef[lp] * (P - 1 - u)));
    }
    switch (k->pack) {
      case kPackU8:
        static_cast<uint8_t*>(wp)[u] = static_cast<uint8_t>(v);
        break;
      case kPackSplit:
        static_cast<uint8_t*>(wp)[u] = static_cast<uint8_t>(v & 0xFF);
        static_cast<int8_t*>(wp)[txp + u] = static_cast<int8_t>(v >> 8);
        break;
      case kPackI16:
        static_cast<int16_t*>(wp)[u] = static_cast<int16_t>(v);
        break;
    }
    wprefix[u + 1] = wprefix[u] + v;
  }
  }
  const uint8_t* xrow = xp;
  CorrArgs g;
  g.xrows = &xrow;
  g.w = wp;
  g.wprefix = wprefix;
  g.kh = 1;
  g.txp = txp;
  g.restrict_taps = true;
  g.vlo = P - 1;
  g.vhi = P - 1 + Q;
  DstRow d = {n.dst.data, n.dst.elem, n.dst.base};
  for (int64_t c0 = 0; c0 < OX; c0 += kChunk) {
    const int64_t cn = OX - c0 < kChunk ? OX - c0 : kChunk;
    const int64_t nb = (cn + k->block - 1) / k->block;
    for (int64_t u0 = 0; u0 < txp; u0 += chunk) {
      g.u_begin = u0;
      g.u_end = u0 + chunk < txp ? u0 + chunk : txp;
      k->fn(acc, c0, nb, g);
      DstRow dc = d;
      dc.index += c0;
      WriteRow(dc, acc, cn, false, nonneg);
    }
  }
  *what = k->name;
  return true;
}

// --- GEMM ------------------------------------------------------------------

bool RunGemm(const Nest& n, const Array& A, const Array& B, int li, int lj,
             int lk, Isa isa, const char** what) {
  if (A.elem != kU8 || B.elem != kU8) {
    *what = "gemm: element types";
    return false;
  }
  const GemmKernel* k = PickGemm(isa);
  if (k == nullptr) {
    *what = "gemm: no kernel for this CPU";
    return false;
  }
  const int64_t M = n.trip[li], N = n.trip[lj], K = n.trip[lk];
  const int64_t ci = n.dst.coef[li];
  const int64_t ai = A.coef[li], ak = A.coef[lk];
  const int64_t bk = B.coef[lk], bj = B.coef[lj];
  const int64_t kc_max = Is64(n.dst.elem) ? 65536 : K;
  const int64_t kc = K < kc_max ? K : kc_max;
  GemmPack p;
  p.kpad = RoundUp(kc, k->kgroup);
  p.npad = RoundUp(N, k->nblock);
  ArenaScope arena;
  uint8_t* bpack = static_cast<uint8_t*>(arena.Take(p.npad * p.kpad));
  int32_t* colsum = static_cast<int32_t*>(arena.Take(p.npad * 4));
  const int64_t mr = k->mr;
  uint8_t* apanel = static_cast<uint8_t*>(arena.Take(p.kpad * mr));
  int32_t* tmp = static_cast<int32_t*>(arena.Take(mr * p.npad * 4));
  if (bpack == nullptr || colsum == nullptr || apanel == nullptr || tmp == nullptr) {
    *what = "gemm: out of memory";
    return false;
  }
  const bool store = n.reduce;
  for (int64_t k0 = 0; k0 < K; k0 += kc) {
    const int64_t kn = K - k0 < kc ? K - k0 : kc;
    GemmPack pc = p;
    pc.kpad = RoundUp(kn, k->kgroup);
    k->pack_b(bpack, colsum, B, N, bk, bj, k0, kn, pc);
    for (int64_t i0 = 0; i0 < M; i0 += mr) {
      const int64_t rows = M - i0 < mr ? M - i0 : mr;
      k->pack_a(apanel, A, i0, rows, ai, ak, k0, kn, pc);
      k->fn(tmp, apanel, bpack, colsum, pc);
      for (int64_t r = 0; r < rows; r++) {
        DstRow d = {n.dst.data, n.dst.elem, n.dst.base + ci * (i0 + r)};
        WriteRow(d, tmp + r * p.npad, N, store && k0 == 0, /*unsigned_sum=*/true);
      }
    }
  }
  *what = k->name;
  return true;
}

}  // namespace

// ===========================================================================

Isa CpuIsa() {
  static const Isa isa = DetectIsa();
  return isa;
}

Isa ActiveIsa() {
  const Isa isa = CpuIsa();
  if (g_isa_cap >= 0 && g_isa_cap < static_cast<int32_t>(isa)) {
    // A cap below this architecture's families means none.
    if (isa >= kIsaX64Vnni && g_isa_cap < kIsaX64Vnni) return kIsaNone;
    return static_cast<Isa>(g_isa_cap);
  }
  return isa;
}

void SetIsaCap(int32_t cap) {
  g_isa_cap = cap;
}

void SetWidest(bool widest) {
  g_widest = widest;
}

const char* IsaName(Isa isa) {
  switch (isa) {
    case kIsaNone:
      return "none";
    case kIsaArmDot:
      return "arm64-dotprod";
    case kIsaArmI8mm:
      return "arm64-i8mm";
    case kIsaArmSve:
      return "arm64-sve";
    case kIsaX64Vnni:
      return "x64-avx512-vnni";
    case kIsaX64Amx:
      return "x64-amx-int8";
  }
  return "?";
}

bool RunDot(const Nest& in, int64_t* sum, const char** what) {
  const char* dummy;
  if (what == nullptr) what = &dummy;
  const Isa isa = ActiveIsa();
  if (isa == kIsaNone) {
    *what = "no kernels on this CPU";
    return false;
  }
  if (in.depth != 1 || in.trip[0] <= 0) {
    *what = "dot: shape";
    return false;
  }
  if (!InRange(in.a, in) || !InRange(in.b, in)) {
    *what = "index out of range";
    return false;
  }
  Array a = in.a, b = in.b;
  if (a.coef[0] == -1 && b.coef[0] == -1) {
    a.base += -(in.trip[0] - 1);
    b.base += -(in.trip[0] - 1);
    a.coef[0] = b.coef[0] = 1;
  }
  if (a.coef[0] != 1 || b.coef[0] != 1) {
    *what = "dot: strides";
    return false;
  }
  const uint8_t* pa = static_cast<const uint8_t*>(a.data) + a.base;
  const uint8_t* pb = static_cast<const uint8_t*>(b.data) + b.base;
  const int64_t n = in.trip[0];
#if defined(RAYA_NEST_X64)
  if (isa >= kIsaX64Vnni && a.elem == kU8 && b.elem == kU8) {
    *sum = static_cast<int64_t>(DotX64U8(pa, pb, n));
    *what = "x64-vnni-dot-vpdpbusd";
    return true;
  }
#endif
#if defined(RAYA_NEST_ARM64)
#if defined(RAYA_NEST_SVE)
  // SVE's 256-bit loads win once the data comes from beyond L1/L2.
  if (isa == kIsaArmSve && (n >= (1 << 19) || g_widest) && a.elem == b.elem && (a.elem == kU8 || a.elem == kI8)) {
    *sum = static_cast<int64_t>(a.elem == kU8 ? DotSve<false>(pa, pb, n) : DotSve<true>(pa, pb, n));
    *what = a.elem == kU8 ? "arm64-sve-udot-dot" : "arm64-sve-sdot-dot";
    return true;
  }
#endif
  if (isa >= kIsaArmDot && isa < kIsaX64Vnni) {
    if (a.elem == kU8 && b.elem == kU8) {
      *sum = static_cast<int64_t>(DotNeon<false>(pa, pb, n));
      *what = "arm64-udot-dot";
      return true;
    }
    if (a.elem == kI8 && b.elem == kI8) {
      *sum = static_cast<int64_t>(DotNeon<true>(pa, pb, n));
      *what = "arm64-sdot-dot";
      return true;
    }
  }
#endif
  (void)pa;
  (void)pb;
  (void)n;
  *what = "dot: element types";
  return false;
}

void RunScalar(const Nest& n) {
  const int d = n.depth;
  for (int l = 0; l < d; l++) {
    if (n.trip[l] <= 0) return;
  }
  int64_t c[kMaxDepth] = {0, 0, 0, 0};
  if (n.reduce) {
    const int64_t inner = n.trip[d - 1];
    while (true) {
      int64_t s = 0;
      for (c[d - 1] = 0; c[d - 1] < inner; c[d - 1]++) {
        s = WAdd(s, WMul(LoadElem(n.a.data, n.a.elem, IndexOf(n.a, c, d)),
                         LoadElem(n.b.data, n.b.elem, IndexOf(n.b, c, d))));
      }
      c[d - 1] = 0;
      StoreElem(n.dst.data, n.dst.elem, IndexOf(n.dst, c, d), s);
      int l = d - 2;
      while (l >= 0 && ++c[l] == n.trip[l]) c[l--] = 0;
      if (l < 0) return;
    }
  }
  while (true) {
    const int64_t i = IndexOf(n.dst, c, d);
    const int64_t p = WMul(LoadElem(n.a.data, n.a.elem, IndexOf(n.a, c, d)),
                           LoadElem(n.b.data, n.b.elem, IndexOf(n.b, c, d)));
    StoreElem(n.dst.data, n.dst.elem, i,
              WAdd(LoadElem(n.dst.data, n.dst.elem, i), p));
    int l = d - 1;
    while (l >= 0 && ++c[l] == n.trip[l]) c[l--] = 0;
    if (l < 0) return;
  }
}

bool Run(const Nest& in, const char** what) {
  const char* dummy;
  if (what == nullptr) what = &dummy;
  const Isa isa = ActiveIsa();
  if (isa == kIsaNone) {
    *what = "no kernels on this CPU";
    return false;
  }
  if (in.depth < 1 || in.depth > kMaxDepth) {
    *what = "depth";
    return false;
  }
  for (int l = 0; l < in.depth; l++) {
    if (in.trip[l] <= 0) {
      *what = "empty loop";
      return false;
    }
  }
  if (!InRange(in.dst, in) || !InRange(in.a, in) || !InRange(in.b, in)) {
    *what = "index out of range";
    return false;
  }
  if (Overlaps(in.dst, in.a) || Overlaps(in.dst, in.b)) {
    *what = "destination shares memory with a source";
    return false;
  }
  if (in.reduce && in.dst.coef[in.depth - 1] != 0) {
    *what = "reduce: destination moves in the inner loop";
    return false;
  }
  // Drop loops of one iteration (their counter is always 0).
  Nest n;
  n.reduce = in.reduce;
  n.dst = in.dst;
  n.a = in.a;
  n.b = in.b;
  int d = 0;
  int inner = -1;  // the reduction loop, renumbered
  for (int l = 0; l < in.depth; l++) {
    if (in.trip[l] == 1 && !(in.reduce && l == in.depth - 1)) continue;
    n.trip[d] = in.trip[l];
    n.dst.coef[d] = in.dst.coef[l];
    n.a.coef[d] = in.a.coef[l];
    n.b.coef[d] = in.b.coef[l];
    if (l == in.depth - 1) inner = d;
    d++;
  }
  n.depth = d;
  for (int l = d; l < kMaxDepth; l++) {
    n.trip[l] = 1;
    n.dst.coef[l] = n.a.coef[l] = n.b.coef[l] = 0;
  }
  if (n.reduce && inner != d - 1) {
    *what = "reduce: inner loop";
    return false;
  }
  // Which arrays each loop moves.
  int mask[kMaxDepth];
  for (int l = 0; l < d; l++) {
    mask[l] = (n.dst.coef[l] != 0 ? 1 : 0) | (n.a.coef[l] != 0 ? 2 : 0) |
              (n.b.coef[l] != 0 ? 4 : 0);
  }
  // GEMM: one loop each in (dst, a), (dst, b), (a, b).
  if (d == 3) {
    int li = -1, lj = -1, lk = -1, nfound = 0;
    bool swap = false;
    for (int l = 0; l < 3; l++) {
      if (mask[l] == 3) li = l, nfound++;
      if (mask[l] == 5) lj = l, nfound++;
      if (mask[l] == 6) lk = l, nfound++;
    }
    if (nfound == 3 && li >= 0 && lj >= 0 && lk >= 0) {
      if (n.reduce && lk != d - 1) {
        *what = "gemm: reduce over the wrong loop";
        return false;
      }
      const Array* A = &n.a;
      const Array* B = &n.b;
      // Make dst's unit step the column loop j.
      if (n.dst.coef[lj] == -1) FlipLoop(&n, lj);
      if (n.dst.coef[li] == -1) FlipLoop(&n, li);
      if (n.dst.coef[lj] != 1 && n.dst.coef[li] == 1) {
        // C^T = B^T A^T.
        int t = li;
        li = lj;
        lj = t;
        swap = true;
      }
      if (swap) {
        A = &n.b;
        B = &n.a;
      }
      const int64_t ci = n.dst.coef[li];
      if (n.dst.coef[lj] != 1 || (ci < 0 ? -ci : ci) < n.trip[lj]) {
        *what = "gemm: destination layout";
        return false;
      }
      return RunGemm(n, *A, *B, li, lj, lk, isa, what);
    }
  }
  // POLY: dst moves with both loops, each source with one.
  if (d == 2 && !n.reduce) {
    for (int sw = 0; sw < 2; sw++) {
      const int ma = sw == 0 ? 3 : 5, mb = sw == 0 ? 5 : 3;
      if (mask[0] == ma && mask[1] == mb) {
        // a moves with loop 0 (sw 0) or 1.
        const int la = sw == 0 ? 0 : 1, lb = 1 - la;
        if (n.dst.coef[la] == -1) FlipLoop(&n, la);
        if (n.dst.coef[lb] == -1) FlipLoop(&n, lb);
        if (n.dst.coef[la] != 1 || n.dst.coef[lb] != 1) {
          *what = "poly: destination steps";
          return false;
        }
        // Taps: a non-byte source if there is one, else the shorter.
        bool a_taps = n.trip[la] <= n.trip[lb];
        if (n.b.elem != kU8) a_taps = false;
        if (n.a.elem != kU8) a_taps = true;
        if (a_taps) return RunPoly(n, n.a, la, n.b, lb, isa, what);
        return RunPoly(n, n.b, lb, n.a, la, isa, what);
      }
    }
  }
  // CORR: output loops move dst and x, tap loops move w and x.
  if (d >= 2) {
    for (int sw = 0; sw < 2; sw++) {
      const int wbit = sw == 0 ? 2 : 4, xbit = sw == 0 ? 4 : 2;
      Nest m = n;
      const Array* w = sw == 0 ? &m.a : &m.b;
      const Array* x = sw == 0 ? &m.b : &m.a;
      int outs[kMaxDepth], taps[kMaxDepth], no = 0, nt = 0;
      bool ok = true;
      for (int l = 0; l < d; l++) {
        if (mask[l] == (1 | xbit)) {
          outs[no++] = l;
        } else if (mask[l] == (wbit | xbit)) {
          taps[nt++] = l;
        } else {
          ok = false;
        }
      }
      if (!ok || no < 1 || no > 2 || nt < 1 || nt > 2) continue;
      CorrShape s = {w, x, -1, -1, -1, -1};
      // ox: dst step 1 and x step 1 (after flipping).
      for (int i = 0; i < no && s.ox < 0; i++) {
        const int l = outs[i];
        if (m.dst.coef[l] == -1 && x->coef[l] == -1) FlipLoop(&m, l);
        if (m.dst.coef[l] == 1 && x->coef[l] == 1) {
          s.ox = l;
          if (no == 2) s.oy = outs[1 - i];
        }
      }
      for (int i = 0; i < nt && s.tx < 0; i++) {
        const int l = taps[i];
        if (x->coef[l] == -1) FlipLoop(&m, l);
        if (x->coef[l] == 1 && (w->coef[l] == 1 || w->coef[l] == -1)) {
          s.tx = l;
          if (nt == 2) s.ty = taps[1 - i];
        }
      }
      if (s.ox < 0 || s.tx < 0) continue;
      if (m.reduce && (s.ty >= 0 || s.tx != d - 1)) {
        *what = "corr: reduce over more than the inner taps";
        return false;
      }
      return RunCorr(m, s, isa, what);
    }
  }
  *what = "no kernel for this loop shape";
  return false;
}

}  // namespace raya_nest
}  // namespace dart
