// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-035): standalone exactness test and timing for the loop-nest
// kernels (runtime/vm/raya_nest_kernels.cc), without the VM.
//
//   clang++ -O2 -std=c++17 -I runtime runtime/vm/raya_nest_kernels.cc \
//       benchmarks/RayaIntVec/kernels/nest_kernels_test.cc -o nest_test
//   ./nest_test test [iterations]   every kernel family this CPU has, against
//                                   the scalar nest on random shapes
//   ./nest_test bench               the benchmark rows, kernel time only
//
// test compares every destination byte with the scalar nest (the loops
// exactly as written), for random data, each element type's edge values,
// every output length and start in a range, all loop orders and directions,
// and checks that out-of-range or aliased nests are refused.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <vector>

#include "vm/raya_nest_kernels.h"

using namespace dart::raya_nest;

static uint64_t g_rng = 0x9E3779B97F4A7C15ull;
static uint64_t Rnd() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 7;
  g_rng ^= g_rng << 17;
  return g_rng;
}
static int64_t RndIn(int64_t lo, int64_t hi) {  // [lo, hi]
  return lo + static_cast<int64_t>(Rnd() % static_cast<uint64_t>(hi - lo + 1));
}

static int ElemSize(Elem e) {
  return 1 << (static_cast<int>(e) >> 1);
}

struct Buf {
  std::vector<uint8_t> bytes;
  Elem elem;
  int64_t length;
};

static void Fill(Buf* b, int mode) {
  const int sz = ElemSize(b->elem);
  for (int64_t i = 0; i < b->length * sz; i++) {
    uint8_t v;
    switch (mode) {
      case 0:
        v = static_cast<uint8_t>(Rnd());
        break;
      case 1:  // all ones: the largest unsigned, -1 signed
        v = 0xFF;
        break;
      case 2:  // the most negative signed / 0x80 patterns
        v = (i % sz == sz - 1) ? 0x80 : 0x00;
        break;
      case 3:  // the largest positive signed
        v = (i % sz == sz - 1) ? 0x7F : 0xFF;
        break;
      default:
        v = static_cast<uint8_t>(Rnd() & 1);
        break;
    }
    b->bytes[i] = v;
  }
}

static Buf MakeBuf(Elem e, int64_t length) {
  Buf b;
  b.elem = e;
  b.length = length;
  b.bytes.resize(length * ElemSize(e) + 64);
  return b;
}

// Smallest length that holds the access over the box (base chosen so the
// lowest index is `slack_lo`).
static void Place(Array* a, const int64_t* trip, int depth, int64_t slack_lo,
                  int64_t slack_hi, int64_t* length) {
  int64_t lo = 0, hi = 0;
  for (int l = 0; l < depth; l++) {
    const int64_t t = a->coef[l] * (trip[l] - 1);
    if (t < 0) lo += t; else hi += t;
  }
  a->base = slack_lo - lo;
  *length = slack_lo + (hi - lo) + 1 + slack_hi;
}

struct Case {
  const char* name;
  Nest nest;
  Buf dst, a, b;
};

static const Elem kDstElems[] = {kU8, kI8, kU16, kI16, kU32, kI32, kU64, kI64};

// A random nest of one of the kernel shapes; loop order shuffled, loops
// randomly reversed.
static bool RandomCase(Case* c, int shape, int64_t scale) {
  Nest& n = c->nest;
  memset(&n, 0, sizeof(n));
  int64_t trip[4] = {1, 1, 1, 1};
  int64_t cd[4] = {0}, ca[4] = {0}, cb[4] = {0};
  Elem ae = kU8, be = kU8;
  Elem de = kDstElems[RndIn(0, 7)];
  int depth = 0;
  bool reduce = false;
  // Roles in a canonical order, permuted below.
  switch (shape) {
    case 0: {  // GEMM accumulate: i, k, j
      c->name = "gemm";
      const int64_t M = RndIn(1, 3 * scale), N = RndIn(1, 3 * scale),
                    K = RndIn(1, 4 * scale);
      depth = 3;
      trip[0] = M; trip[1] = K; trip[2] = N;
      const bool at = Rnd() & 1, bt = Rnd() & 1;
      const int64_t ldc = N + RndIn(0, 3);
      cd[0] = ldc; cd[2] = 1;
      if (at) { ca[0] = 1; ca[1] = M + RndIn(0, 2); } else { ca[0] = K + RndIn(0, 2); ca[1] = 1; }
      if (bt) { cb[1] = 1; cb[2] = K + RndIn(0, 2); } else { cb[1] = N + RndIn(0, 2); cb[2] = 1; }
      break;
    }
    case 1: {  // GEMM reduce: i, j, k (k innermost)
      c->name = "gemm-reduce";
      const int64_t M = RndIn(1, 3 * scale), N = RndIn(1, 3 * scale),
                    K = RndIn(1, 4 * scale);
      depth = 3;
      reduce = true;
      trip[0] = M; trip[1] = N; trip[2] = K;
      cd[0] = N + RndIn(0, 3); cd[1] = 1;
      ca[0] = K + RndIn(0, 2); ca[2] = 1;
      cb[1] = K + RndIn(0, 2); cb[2] = 1;
      if (Rnd() & 1) { cb[1] = 1; cb[2] = N + RndIn(0, 2); }
      break;
    }
    case 2: {  // FIR: t outer, o inner
      c->name = "fir";
      const int64_t T = RndIn(1, scale / 2 + 2), O = RndIn(1, 40 * scale);
      depth = 2;
      trip[0] = T; trip[1] = O;
      ae = (Elem)(Rnd() % 3 == 0 ? kU8 : (Rnd() & 1 ? kI8 : kI16));
      ca[0] = (Rnd() & 1) ? 1 : -1;  // taps forward or reversed
      cb[0] = 1; cb[1] = 1;
      cd[1] = 1;
      break;
    }
    case 3: {  // 2-D correlation: ty, tx, oy, ox
      c->name = "conv2d";
      const int64_t KH = RndIn(1, 5), KW = RndIn(1, 7), OH = RndIn(1, scale),
                    OW = RndIn(1, 12 * scale);
      depth = 4;
      trip[0] = KH; trip[1] = KW; trip[2] = OH; trip[3] = OW;
      ae = (Elem)(Rnd() % 3 == 0 ? kU8 : (Rnd() & 1 ? kI8 : kI16));
      const int64_t xs = OW + KW - 1 + RndIn(0, 3);
      ca[0] = KW + RndIn(0, 2); ca[1] = 1;
      cb[0] = xs; cb[1] = 1; cb[2] = xs; cb[3] = 1;
      cd[2] = OW + RndIn(0, 2); cd[3] = 1;
      break;
    }
    case 4: {  // FIR reduce: o outer, t inner, dst[o] = sum
      c->name = "fir-reduce";
      const int64_t T = RndIn(1, scale + 2), O = RndIn(1, 20 * scale);
      depth = 2;
      reduce = true;
      trip[0] = O; trip[1] = T;
      ae = (Elem)(Rnd() % 3 == 0 ? kU8 : (Rnd() & 1 ? kI8 : kI16));
      ca[1] = 1;
      cb[0] = 1; cb[1] = 1;
      cd[0] = 1;
      break;
    }
    default: {  // POLY: dst[p + q] += a[p] * b[q]
      c->name = "poly";
      const int64_t P = RndIn(1, 20 * scale), Q = RndIn(1, 20 * scale);
      depth = 2;
      trip[0] = P; trip[1] = Q;
      ae = (Elem)(Rnd() % 3 == 0 ? (Rnd() & 1 ? kI8 : kI16) : kU8);
      ca[0] = (Rnd() & 1) ? 1 : -1;
      cb[1] = (Rnd() % 4 == 0) ? 2 : 1;
      cd[0] = 1; cd[1] = 1;
      break;
    }
  }
  // Shuffle the loop order (not the reduction loop) and flip some loops.
  int perm[4] = {0, 1, 2, 3};
  const int nshuffle = reduce ? depth - 1 : depth;
  for (int i = nshuffle - 1; i > 0; i--) {
    const int j = static_cast<int>(RndIn(0, i));
    const int t = perm[i]; perm[i] = perm[j]; perm[j] = t;
  }
  n.depth = depth;
  n.reduce = reduce;
  for (int l = 0; l < depth; l++) {
    const int s = perm[l];
    n.trip[l] = trip[s];
    n.dst.coef[l] = cd[s];
    n.a.coef[l] = ca[s];
    n.b.coef[l] = cb[s];
    if (!(reduce && l == depth - 1) && (Rnd() % 4 == 0)) {
      n.dst.coef[l] = -n.dst.coef[l];
      n.a.coef[l] = -n.a.coef[l];
      n.b.coef[l] = -n.b.coef[l];
    }
  }
  if (Rnd() & 1) {  // a * b or b * a
    Array t = n.a; n.a = n.b; n.b = t;
    const Elem e = ae; ae = be; be = e;
  }
  n.dst.elem = de;
  n.a.elem = ae;
  n.b.elem = be;
  int64_t ld, la, lb;
  Place(&n.dst, n.trip, depth, RndIn(0, 3), RndIn(0, 3), &ld);
  Place(&n.a, n.trip, depth, RndIn(0, 3), RndIn(0, 3), &la);
  Place(&n.b, n.trip, depth, RndIn(0, 3), RndIn(0, 3), &lb);
  c->dst = MakeBuf(de, ld);
  c->a = MakeBuf(ae, la);
  c->b = MakeBuf(be, lb);
  return true;
}

static void Bind(Case* c) {
  c->nest.dst.data = c->dst.bytes.data();
  c->nest.dst.length = c->dst.length;
  c->nest.a.data = c->a.bytes.data();
  c->nest.a.length = c->a.length;
  c->nest.b.data = c->b.bytes.data();
  c->nest.b.length = c->b.length;
}

static int g_fail = 0;

// Run vs RunScalar on the same inputs; returns 1 if the kernel ran.
static int Check(Case* c, const char* isa, bool expect_refuse) {
  Bind(c);
  std::vector<uint8_t> want = c->dst.bytes;
  Nest ref = c->nest;
  ref.dst.data = want.data();
  const char* what = "";
  const bool ran = Run(c->nest, &what);
  if (expect_refuse) {
    if (ran) {
      printf("FAIL %s %s: ran (%s) but must refuse\n", isa, c->name, what);
      g_fail++;
    }
    return 0;
  }
  if (!ran) return 0;
  RunScalar(ref);
  if (memcmp(want.data(), c->dst.bytes.data(), c->dst.length * ElemSize(c->dst.elem)) != 0) {
    int64_t k = 0;
    const int sz = ElemSize(c->dst.elem);
    while (memcmp(want.data() + k * sz, c->dst.bytes.data() + k * sz, sz) == 0) k++;
    printf("FAIL %s %s (%s) depth %d reduce %d trips %lld %lld %lld %lld elems d%d a%d b%d: element %lld differs\n",
           isa, c->name, what, c->nest.depth, c->nest.reduce,
           (long long)c->nest.trip[0], (long long)c->nest.trip[1],
           (long long)c->nest.trip[2], (long long)c->nest.trip[3],
           c->nest.dst.elem, c->nest.a.elem, c->nest.b.elem, (long long)k);
    g_fail++;
  }
  return 1;
}

static int Test(int iters) {
  const Isa top = CpuIsa();
  printf("cpu kernels: %s\n", IsaName(top));
  std::vector<int> caps;
  if (top >= kIsaX64Vnni) {
    for (int i = kIsaX64Vnni; i <= top; i++) caps.push_back(i);
  } else {
    for (int i = kIsaArmDot; i <= top; i++) caps.push_back(i);
  }
  caps.push_back(kIsaNone);
  // Each family, and the top one again with its widest kernels at every size.
  std::vector<int> runs;
  for (int cap : caps) runs.push_back(cap);
  runs.push_back(1000 + top);
  caps = runs;
  for (int c : caps) {
    const int cap = c >= 1000 ? c - 1000 : c;
    SetWidest(c >= 1000);
    SetIsaCap(cap);
    const char* isa = c >= 1000 ? "widest" : IsaName(ActiveIsa());
    int ran[6] = {0}, tried[6] = {0};
    for (int it = 0; it < iters; it++) {
      for (int shape = 0; shape < 6; shape++) {
        Case c;
        const int64_t scale = it % 10 == 0 ? 40 : (it % 3 == 0 ? 12 : 4);
        RandomCase(&c, shape, scale);
        const int mode = it % 7 < 4 ? 0 : it % 7 - 3;
        Fill(&c.a, mode);
        Fill(&c.b, it % 5 == 4 ? 4 : mode);
        Fill(&c.dst, Rnd() % 3 == 0 ? 1 : 0);
        tried[shape]++;
        ran[shape] += Check(&c, isa, false);
        // Out of range by one at either end: refused.
        if (it % 4 == 0) {
          Case r = c;
          Array* arr = (Rnd() % 3 == 0) ? &r.nest.dst : (Rnd() & 1 ? &r.nest.a : &r.nest.b);
          Buf* buf = arr == &r.nest.dst ? &r.dst : (arr == &r.nest.a ? &r.a : &r.b);
          int64_t lo = arr->base, hi = arr->base;
          for (int l = 0; l < r.nest.depth; l++) {
            const int64_t t = arr->coef[l] * (r.nest.trip[l] - 1);
            if (t < 0) lo += t; else hi += t;
          }
          if (Rnd() & 1) {
            arr->base -= lo + 1;  // lowest index -1
          } else {
            buf->length = hi;  // highest index == length
          }
          Check(&r, isa, true);
        }
        // Destination sharing memory with a source: refused.
        if (it % 4 == 2) {
          Case r = c;
          Bind(&r);
          Nest& n = r.nest;
          n.a.data = n.dst.data;
          n.a.length = n.dst.length * ElemSize(n.dst.elem) / ElemSize(n.a.elem);
          if (n.a.length > 0) {
            Buf saved = r.a;
            const bool ok = !Run(n, nullptr);
            if (!ok) {
              printf("FAIL %s %s: aliased nest ran\n", isa, r.name);
              g_fail++;
            }
          }
        }
      }
    }
    printf("%-18s", isa);
    const char* names[6] = {"gemm", "gemm-reduce", "fir", "conv2d", "fir-reduce", "poly"};
    for (int s = 0; s < 6; s++) printf(" %s %d/%d", names[s], ran[s], tried[s]);
    printf("\n");
    if (cap != kIsaNone) {
      for (int s = 0; s < 6; s++) {
        // GEMM needs UMMLA on arm64 (FEAT_I8MM).
        if ((s == 0 || s == 1) && cap == kIsaArmDot) continue;
        if (ran[s] == 0) {
          printf("FAIL %s: shape %s never ran a kernel\n", isa, names[s]);
          g_fail++;
        }
      }
    }
  }
  // Every output length and start, 1-D correlation and poly, all types.
  for (int c : caps) {
    const int cap = c >= 1000 ? c - 1000 : c;
    if (cap == kIsaNone) continue;
    SetWidest(c >= 1000);
    SetIsaCap(cap);
    const char* isa = c >= 1000 ? "widest" : IsaName(ActiveIsa());
    int ran = 0;
    for (int64_t len = 1; len <= 300; len++) {
      for (int shape = 2; shape <= 5; shape += 3) {
        Case c;
        RandomCase(&c, shape, 4);
        c.nest.trip[c.nest.trip[0] > c.nest.trip[1] ? 0 : 1] = len;
        int64_t ld, la, lb;
        const int64_t start = len % 5;
        Place(&c.nest.dst, c.nest.trip, c.nest.depth, start, len % 3, &ld);
        Place(&c.nest.a, c.nest.trip, c.nest.depth, start, 0, &la);
        Place(&c.nest.b, c.nest.trip, c.nest.depth, 0, len % 2, &lb);
        c.dst = MakeBuf(c.nest.dst.elem, ld);
        c.a = MakeBuf(c.nest.a.elem, la);
        c.b = MakeBuf(c.nest.b.elem, lb);
        Fill(&c.a, len % 4);
        Fill(&c.b, (len / 4) % 4);
        Fill(&c.dst, 0);
        ran += Check(&c, isa, false);
      }
    }
    printf("%-18s lengths 1..300: %d kernel runs\n", isa, ran);
  }
  // Dot products (RunDot): every length 0..600 and some long ones, edges.
  for (int c : caps) {
    const int cap = c >= 1000 ? c - 1000 : c;
    if (cap == kIsaNone) continue;
    SetWidest(c >= 1000);
    SetIsaCap(cap);
    const char* isa = c >= 1000 ? "widest" : IsaName(ActiveIsa());
    int ran = 0;
    for (int64_t len = 0; len <= 700; len++) {
      const int64_t n = len <= 600 ? len : (len - 600) * 4099 + 77;
      for (int es = 0; es < 2; es++) {
        const Elem e = es == 0 ? kU8 : kI8;
        Buf a = MakeBuf(e, n + 5), b = MakeBuf(e, n + 3);
        Fill(&a, len % 5 == 0 ? 1 : (len % 5 == 1 ? 2 : 0));
        Fill(&b, len % 7 == 0 ? 1 : (len % 7 == 1 ? 2 : 0));
        Nest d;
        memset(&d, 0, sizeof(d));
        d.depth = 1;
        d.trip[0] = n;
        const bool rev = (len % 3) == 2;
        d.a = {a.bytes.data(), a.length, e, rev ? n + 1 : len % 4, {rev ? -1 : 1}};
        d.b = {b.bytes.data(), b.length, e, rev ? n - 1 + (len % 2) : len % 3, {rev ? -1 : 1}};
        int64_t got = 0;
        const char* what = "";
        if (!RunDot(d, &got, &what)) continue;
        ran++;
        uint64_t want = 0;
        for (int64_t i = 0; i < n; i++) {
          const int64_t x = e == kU8 ? a.bytes[d.a.base + d.a.coef[0] * i]
                                     : static_cast<int8_t>(a.bytes[d.a.base + d.a.coef[0] * i]);
          const int64_t y = e == kU8 ? b.bytes[d.b.base + d.b.coef[0] * i]
                                     : static_cast<int8_t>(b.bytes[d.b.base + d.b.coef[0] * i]);
          want += static_cast<uint64_t>(x * y);
        }
        if (static_cast<uint64_t>(got) != want) {
          printf("FAIL %s dot (%s) n %lld elem %d: %lld != %lld\n", isa, what, (long long)n, e,
                 (long long)got, (long long)want);
          g_fail++;
        }
        // One past the end: refused.
        Nest r = d;
        r.a.length = rev ? n : d.a.base + n - 1;
        if (n > 0 && RunDot(r, &got, nullptr)) {
          printf("FAIL %s dot: out of range ran\n", isa);
          g_fail++;
        }
      }
    }
    printf("%-18s dot: %d kernel runs\n", isa, ran);
    if (ran == 0) {
      printf("FAIL %s: dot never ran\n", isa);
      g_fail++;
    }
  }
  SetIsaCap(-1);
  SetWidest(false);
  printf(g_fail ? "FAILED %d\n" : "PASS\n", g_fail);
  return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------------------

static double NowNs() {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e9 + t.tv_nsec;
}

template <typename F>
static double Measure(F f) {
  f();
  int64_t reps = 1;
  for (;;) {
    const double t0 = NowNs();
    for (int64_t r = 0; r < reps; r++) f();
    const double ms = (NowNs() - t0) / 1e6;
    if (ms >= 60) break;
    reps *= ms < 8 ? 8 : 2;
  }
  double best = 1e300;
  for (int b = 0; b < 5; b++) {
    const double t0 = NowNs();
    for (int64_t r = 0; r < reps; r++) f();
    const double ns = (NowNs() - t0) / reps;
    if (ns < best) best = ns;
  }
  return best;
}

static void Emit(const char* cas, int64_t size, const char* impl, const char* kernel, double ns) {
  printf("{\"case\":\"%s\",\"size\":%lld,\"impl\":\"%s\",\"kernel\":\"%s\",\"ns\":%.5g}\n", cas,
         (long long)size, impl, kernel, ns);
}

static Array Arr(void* d, int64_t len, Elem e, int64_t base, int64_t c0, int64_t c1,
                 int64_t c2 = 0, int64_t c3 = 0) {
  Array a;
  a.data = d;
  a.length = len;
  a.elem = e;
  a.base = base;
  a.coef[0] = c0;
  a.coef[1] = c1;
  a.coef[2] = c2;
  a.coef[3] = c3;
  return a;
}

static int Bench() {
  printf("{\"cpu_kernels\":\"%s\",\"active\":\"%s\"}\n", IsaName(CpuIsa()), IsaName(ActiveIsa()));
  std::vector<uint8_t> a(1 << 22), b(1 << 22);
  for (auto& v : a) v = Rnd();
  for (auto& v : b) v = Rnd();
  std::vector<uint8_t> a01(1 << 20), b01(1 << 20);
  for (auto& v : a01) v = Rnd() & 1;
  for (auto& v : b01) v = Rnd() & 1;
  std::vector<int64_t> c64(1 << 22);
  std::vector<int32_t> c32(1 << 22);
  std::vector<int16_t> h(16);
  for (auto& v : h) v = static_cast<int16_t>(Rnd());
  const char* what = "";
  for (int64_t n : {4096, 65536, 1048576}) {
    Nest d;
    memset(&d, 0, sizeof(d));
    d.depth = 1;
    d.trip[0] = n;
    d.a = Arr(a.data(), n, kU8, 0, 1, 0);
    d.b = Arr(b.data(), n, kU8, 0, 1, 0);
    int64_t s = 0;
    volatile int64_t sink = 0;
    Emit("dot", n, "kernel", (RunDot(d, &s, &what), what), Measure([&] {
      RunDot(d, &s, nullptr);
      sink = sink + s;
    }));
  }
  for (int64_t n : {64, 256, 1024, 4096}) {
    Nest p;
    memset(&p, 0, sizeof(p));
    p.depth = 2;
    p.trip[0] = n;
    p.trip[1] = n;
    p.a = Arr(a.data(), n, kU8, 0, 1, 0);
    p.b = Arr(b.data(), n, kU8, 0, 0, 1);
    p.dst = Arr(c64.data(), 2 * n - 1, kI64, 0, 1, 1);
    Emit("poly", n, "kernel_i64", (Run(p, &what), what), Measure([&] {
      memset(c64.data(), 0, (2 * n - 1) * 8);
      Run(p, nullptr);
    }));
    p.dst = Arr(c32.data(), 2 * n - 1, kI32, 0, 1, 1);
    Emit("poly", n, "kernel_i32", (Run(p, &what), what), Measure([&] {
      memset(c32.data(), 0, (2 * n - 1) * 4);
      Run(p, nullptr);
    }));
  }
  for (int64_t n : {64, 256, 512}) {
    // Row form: i, k, j.
    Nest r;
    memset(&r, 0, sizeof(r));
    r.depth = 3;
    r.trip[0] = r.trip[1] = r.trip[2] = n;
    r.a = Arr(a01.data(), n * n, kU8, 0, n, 1, 0);
    r.b = Arr(b01.data(), n * n, kU8, 0, 0, n, 1);
    r.dst = Arr(c32.data(), n * n, kI32, 0, n, 0, 1);
    Emit("maxel", n, "kernel_rows", (Run(r, &what), what), Measure([&] {
      memset(c32.data(), 0, n * n * 4);
      Run(r, nullptr);
    }));
    // Dot form: i, j, k, reduce.
    Nest d;
    memset(&d, 0, sizeof(d));
    d.depth = 3;
    d.reduce = true;
    d.trip[0] = d.trip[1] = d.trip[2] = n;
    d.a = Arr(a01.data(), n * n, kU8, 0, n, 0, 1);
    d.b = Arr(b01.data(), n * n, kU8, 0, 0, n, 1);
    d.dst = Arr(c32.data(), n * n, kI32, 0, n, 1, 0);
    Emit("maxel", n, "kernel_dot", (Run(d, &what), what), Measure([&] { Run(d, nullptr); }));
  }
  for (int64_t n : {65536, 1048576}) {
    Nest f;
    memset(&f, 0, sizeof(f));
    f.depth = 2;
    f.trip[0] = 16;
    f.trip[1] = n;
    f.a = Arr(h.data(), 16, kI16, 0, 1, 0);
    f.b = Arr(a.data(), n + 16, kU8, 0, 1, 1);
    f.dst = Arr(c32.data(), n, kI32, 0, 0, 1);
    Emit("fir", n, "kernel", (Run(f, &what), what), Measure([&] {
      memset(c32.data(), 0, n * 4);
      Run(f, nullptr);
    }));
  }
  for (int64_t n : {256, 1024}) {
    const int64_t ow = n - 2;
    Nest c;
    memset(&c, 0, sizeof(c));
    c.depth = 4;
    c.trip[0] = 3;
    c.trip[1] = 3;
    c.trip[2] = ow;
    c.trip[3] = ow;
    c.a = Arr(h.data(), 9, kI16, 0, 3, 1, 0, 0);
    c.b = Arr(a.data(), n * n, kU8, 0, n, 1, n, 1);
    c.dst = Arr(c32.data(), ow * ow, kI32, 0, 0, 0, ow, 1);
    Emit("conv2d", n, "kernel", (Run(c, &what), what), Measure([&] {
      memset(c32.data(), 0, ow * ow * 4);
      Run(c, nullptr);
    }));
  }
  return 0;
}

int main(int argc, char** argv) {
  if (argc >= 2 && strcmp(argv[1], "bench") == 0) {
    if (argc >= 3) SetIsaCap(atoi(argv[2]));  // bench <family>: that family only
    return Bench();
  }
  const int iters = argc >= 3 ? atoi(argv[2]) : 400;
  return Test(iters);
}
