// Raya (SP-008) benchmark, C side: the twins of ../dart/RayaSimd.dart.
// Built by tool/raya_bench_simd.sh with clang -O2 (auto-vectorised) and
// -O2 -fno-vectorize -fno-slp-vectorize; the *_neon kernels use arm_neon.h.
// Output: "<kernel>/<variant>\t<ns per element>\t<checksum>", best of 7 runs.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#define N (1 << 20)
static float a[N * 4], b[N * 4], out[N * 4];
static float r[N], g[N], bl[N], y[N], xs[N], ys[N];
static uint32_t rgba[N];
static uint32_t s32 = 1;
static float rnd(void) {
  s32 = s32 * 1664525u + 1013904223u;
  return (s32 >> 8) * (1.0f / 16777216.0f);
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e9 + t.tv_nsec;
}
typedef double (*kernel)(void);
__attribute__((noinline)) static void bench(const char* name, int n, kernel volatile k) {
  double sum = k(), best = 1e300;
  for (int i = 0; i < 7; i++) {
    __asm__ volatile("" ::: "memory");  // keep each run (the kernels are pure)
    double t0 = now();
    sum = k();
    __asm__ volatile("" ::: "memory");
    double t = now() - t0;
    if (t < best) best = t;
  }
  printf("%s\t%.3f\t%.6g\n", name, best / n, sum);
}

// 1. dot4: out[i] = dot(a[i], b[i]) for N vec4 pairs.
static double dot4(void) {
  double s = 0;
  for (int i = 0; i < N; i++) {
    const float* p = a + 4 * i;
    const float* q = b + 4 * i;
    out[i] = (p[0] * q[0] + p[1] * q[1]) + (p[2] * q[2] + p[3] * q[3]);
  }
  for (int i = 0; i < N; i += 1021) s += out[i];
  return s;
}
#if defined(__aarch64__)
static double dot4_neon(void) {
  double s = 0;
  for (int i = 0; i < N; i++) out[i] = vaddvq_f32(vmulq_f32(vld1q_f32(a + 4 * i), vld1q_f32(b + 4 * i)));
  for (int i = 0; i < N; i += 1021) s += out[i];
  return s;
}
#endif

// 2. dot: one long dot product of N*4 floats (a reduction: clang -O2 keeps
// it scalar without -ffast-math; the NEON twin uses 4 FMA accumulators).
static double dot(void) {
  float acc = 0;
  for (int i = 0; i < N * 4; i++) acc += a[i] * b[i];
  return acc;
}
#if defined(__aarch64__)
static double dot_neon(void) {
  float32x4_t acc = vdupq_n_f32(0);
  for (int i = 0; i < N * 4; i += 4) acc = vfmaq_f32(acc, vld1q_f32(a + i), vld1q_f32(b + i));
  return vaddvq_f32(acc);
}
#endif

// 3. luma: y = 0.2126 r + 0.7152 g + 0.0722 b (SoA, element-wise).
static double luma(void) {
  for (int i = 0; i < N; i++) y[i] = 0.2126f * r[i] + 0.7152f * g[i] + 0.0722f * bl[i];
  double s = 0;
  for (int i = 0; i < N; i += 1021) s += y[i];
  return s;
}

// 4. pack: float RGBA in [0, 1] (AoS) -> RGBA8, clamped and rounded.
static double pack(void) {
  for (int i = 0; i < N; i++) {
    uint32_t px = 0;
    for (int c = 0; c < 4; c++) {
      float v = a[4 * i + c] * 1.25f - 0.1f;
      v = v < 0 ? 0 : v > 1 ? 1 : v;
      px |= (uint32_t)(int32_t)roundf(v * 255.0f) << (8 * c);
    }
    rgba[i] = px;
  }
  double s = 0;
  for (int i = 0; i < N; i += 1021) s += rgba[i];
  return s;
}
#if defined(__aarch64__)
static double pack_neon(void) {
  const float32x4_t k = vdupq_n_f32(1.25f), o = vdupq_n_f32(0.1f), z = vdupq_n_f32(0), one = vdupq_n_f32(1);
  const int32x4_t sh = {0, 8, 16, 24};
  for (int i = 0; i < N; i++) {
    float32x4_t v = vsubq_f32(vmulq_f32(vld1q_f32(a + 4 * i), k), o);
    v = vmaxq_f32(vminq_f32(v, one), z);
    int32x4_t q = vcvtq_s32_f32(vrndaq_f32(vmulq_f32(v, vdupq_n_f32(255.0f))));
    rgba[i] = vaddvq_u32(vreinterpretq_u32_s32(vshlq_s32(q, sh)));
  }
  double s = 0;
  for (int i = 0; i < N; i += 1021) s += rgba[i];
  return s;
}
#endif

// 5. axpy: ys[i] = 2 xs[i] + ys[i] (element-wise, the auto-vectoriser's case).
static double axpy(void) {
  for (int i = 0; i < N; i++) ys[i] = xs[i] * 2.0f + ys[i] * 0.5f;
  double s = 0;
  for (int i = 0; i < N; i += 1021) s += ys[i];
  return s;
}

// 6-10. Raya (SP-022): M = 4096-element arrays, REPS runs per call (the
// asm barrier keeps every run). sum_f64 and dot_f32 are the Dart loops in
// double (a reduction: clang -O2 keeps them scalar without -ffast-math);
// f32fma_opt is float, like the Dart kernel under raya:simd-f32.
#define M 4096
#define REPS 256
static float fa[M], fb[M], fc[M], fo[M];
static double da[M];

static double f32add(void) {
  for (int r = 0; r < REPS; r++) {
    __asm__ volatile("" ::: "memory");
    for (int i = 0; i < M; i++) fo[i] = fa[i] + fb[i];
  }
  return (double)fo[0] + fo[M / 2] + fo[M - 1];
}

static double f32fma_opt(void) {
  for (int r = 0; r < REPS; r++) {
    __asm__ volatile("" ::: "memory");
    for (int i = 0; i < M; i++) fo[i] = fa[i] * fb[i] + fc[i];
  }
  return (double)fo[0] + fo[M / 2] + fo[M - 1];
}

static double sum_f64(void) {
  double total = 0;
  for (int r = 0; r < REPS; r++) {
    __asm__ volatile("" ::: "memory");
    double s = 0;
    for (int i = 0; i < M; i++) s += da[i];
    total += s;
  }
  return total;
}

static double dot_f32(void) {
  double total = 0;
  for (int r = 0; r < REPS; r++) {
    __asm__ volatile("" ::: "memory");
    double s = 0;
    for (int i = 0; i < M; i++) s += (double)fa[i] * (double)fb[i];
    total += s;
  }
  return total;
}

static double max_f64(void) {
  double total = 0;
  for (int r = 0; r < REPS; r++) {
    __asm__ volatile("" ::: "memory");
    double m = -INFINITY;
    for (int i = 0; i < M; i++) m = fmax(m, da[i]);
    total += m;
  }
  return total;
}

int main(void) {
  for (int i = 0; i < N * 4; i++) {
    a[i] = rnd();
    b[i] = rnd();
  }
  for (int i = 0; i < M; i++) {
    fa[i] = rnd();
    fb[i] = rnd();
    fc[i] = rnd();
    da[i] = rnd();
  }
  for (int i = 0; i < N; i++) {
    r[i] = rnd();
    g[i] = rnd();
    bl[i] = rnd();
    xs[i] = rnd();
    ys[i] = rnd();
  }
  bench("dot4/scalar", N, dot4);
  bench("dot/scalar", N * 4, dot);
  bench("luma/scalar", N, luma);
  bench("pack/scalar", N, pack);
  bench("axpy/scalar", N, axpy);
  bench("f32add/scalar", M * REPS, f32add);
  bench("f32fma_opt/scalar", M * REPS, f32fma_opt);
  bench("sum_f64/scalar", M * REPS, sum_f64);
  bench("dot_f32/scalar", M * REPS, dot_f32);
  bench("max_f64/scalar", M * REPS, max_f64);
#if defined(__aarch64__)
  bench("dot4/neon", N, dot4_neon);
  bench("dot/neon", N * 4, dot_neon);
  bench("pack/neon", N, pack_neon);
#endif
  return 0;
}
