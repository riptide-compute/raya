// Raya (SP-034) benchmark, the C side: the same loops as
// benchmarks/RayaIntVec/raya/intvec_bench.ray, written plainly, for
// gcc -O3 -march=native (its auto-vectoriser).
//
//   gcc -O3 -march=native -o intvec_bench_c intvec_bench.c
//   ./intvec_bench_c <case> <size> <label>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char* g_case;
static long g_size;
static const char* g_label;
static volatile int64_t g_sink;

static double now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e9 + t.tv_nsec;
}

static void emit(const char* impl, double ns) {
  printf("{\"case\":\"%s\",\"size\":%ld,\"impl\":\"%s\",\"label\":\"%s\",\"ns\":%.5g}\n", g_case, g_size,
         impl, g_label, ns);
}

typedef int64_t (*body_fn)(void*, int64_t);
static double measure(body_fn f, void* ctx) {
  g_sink ^= f(ctx, 1);
  int64_t reps = 1;
  for (;;) {
    double t0 = now_ns();
    g_sink ^= f(ctx, reps);
    double ms = (now_ns() - t0) / 1e6;
    if (ms >= 60 || reps > (1LL << 40)) break;
    reps *= ms < 8 ? 8 : 2;
  }
  double best = 1e300;
  for (int b = 0; b < 5; b++) {
    double t0 = now_ns();
    g_sink ^= f(ctx, reps);
    double ns = (now_ns() - t0) / reps;
    if (ns < best) best = ns;
  }
  return best;
}

static uint64_t rng_state = 20261201;
static uint64_t rnd(void) {
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return rng_state;
}
static uint8_t* bytes(long n, int max) {
  uint8_t* a = malloc(n + 64);
  for (long i = 0; i < n; i++) a[i] = rnd() % (max + 1);
  return a;
}

typedef struct {
  long n;
  uint8_t *a, *b, *bt;
  int16_t* h;
  int64_t* c64;
  int32_t* c32;
} ctx_t;

__attribute__((noinline)) static int64_t dot(const uint8_t* a, const uint8_t* b, long n) {
  int64_t s = 0;
  for (long i = 0; i < n; i++) s += a[i] * b[i];
  return s;
}
static int64_t dot_body(void* v, int64_t reps) {
  ctx_t* x = v;
  int64_t s = 0;
  for (int64_t r = 0; r < reps; r++) {
    s += dot(x->a, x->b, x->n);
    __asm__ volatile("" ::: "memory");  // dot is pure: keep one call per rep
  }
  return s;
}

__attribute__((noinline)) static void poly64(const uint8_t* a, const uint8_t* b, int64_t* c, long n) {
  memset(c, 0, sizeof(int64_t) * (2 * n - 1));
  for (long i = 0; i < n; i++) {
    int64_t ai = a[i];
    for (long j = 0; j < n; j++) c[i + j] += ai * b[j];
  }
}
__attribute__((noinline)) static void poly32(const uint8_t* a, const uint8_t* b, int32_t* c, long n) {
  memset(c, 0, sizeof(int32_t) * (2 * n - 1));
  for (long i = 0; i < n; i++) {
    int32_t ai = a[i];
    for (long j = 0; j < n; j++) c[i + j] += ai * b[j];
  }
}
static int64_t poly64_body(void* v, int64_t reps) {
  ctx_t* x = v;
  for (int64_t r = 0; r < reps; r++) poly64(x->a, x->b, x->c64, x->n);
  return x->c64[x->n];
}
static int64_t poly32_body(void* v, int64_t reps) {
  ctx_t* x = v;
  for (int64_t r = 0; r < reps; r++) poly32(x->a, x->b, x->c32, x->n);
  return x->c32[x->n];
}

__attribute__((noinline)) static void maxel_rows(const uint8_t* a, const uint8_t* b, int32_t* c, long n) {
  memset(c, 0, sizeof(int32_t) * n * n);
  for (long i = 0; i < n; i++)
    for (long k = 0; k < n; k++) {
      int32_t aik = a[i * n + k];
      if (!aik) continue;
      for (long j = 0; j < n; j++) c[i * n + j] += aik * b[k * n + j];
    }
}
__attribute__((noinline)) static void maxel_dot(const uint8_t* a, const uint8_t* bt, int32_t* c, long n) {
  for (long i = 0; i < n; i++)
    for (long j = 0; j < n; j++) {
      int32_t s = 0;
      const uint8_t *p = a + i * n, *q = bt + j * n;
      for (long k = 0; k < n; k++) s += p[k] * q[k];
      c[i * n + j] = s;
    }
}
static int64_t maxel_rows_body(void* v, int64_t reps) {
  ctx_t* x = v;
  for (int64_t r = 0; r < reps; r++) maxel_rows(x->a, x->b, x->c32, x->n);
  return x->c32[1];
}
static int64_t maxel_dot_body(void* v, int64_t reps) {
  ctx_t* x = v;
  for (int64_t r = 0; r < reps; r++) maxel_dot(x->a, x->bt, x->c32, x->n);
  return x->c32[1];
}

__attribute__((noinline)) static void fir(const uint8_t* x, const int16_t* h, int32_t* y, long n, int taps) {
  memset(y, 0, sizeof(int32_t) * n);
  for (int k = 0; k < taps; k++) {
    int32_t hk = h[k];
    for (long i = 0; i < n; i++) y[i] += hk * x[i + k];
  }
}
static int64_t fir_body(void* v, int64_t reps) {
  ctx_t* x = v;
  for (int64_t r = 0; r < reps; r++) fir(x->a, x->h, x->c32, x->n, 16);
  return x->c32[1];
}

__attribute__((noinline)) static void conv2d(const uint8_t* src, long n, const int16_t* k, int32_t* out) {
  long ow = n - 2;
  memset(out, 0, sizeof(int32_t) * ow * ow);
  for (int dy = 0; dy < 3; dy++)
    for (int dx = 0; dx < 3; dx++) {
      int32_t kv = k[dy * 3 + dx];
      for (long y = 0; y < ow; y++) {
        int32_t* o = out + y * ow;
        const uint8_t* s = src + (y + dy) * n + dx;
        for (long x = 0; x < ow; x++) o[x] += kv * s[x];
      }
    }
}
static int64_t conv2d_body(void* v, int64_t reps) {
  ctx_t* x = v;
  for (int64_t r = 0; r < reps; r++) conv2d(x->a, x->n, x->h, x->c32);
  return x->c32[1];
}

int main(int argc, char** argv) {
  g_case = argv[1];
  g_size = atol(argv[2]);
  g_label = argc > 3 ? argv[3] : "";
  long n = g_size;
  ctx_t c = {.n = n};
  if (!strcmp(g_case, "dot")) {
    c.a = bytes(n, 255);
    c.b = bytes(n, 255);
    emit("c", measure(dot_body, &c));
  } else if (!strcmp(g_case, "poly")) {
    c.a = bytes(n, 255);
    c.b = bytes(n, 255);
    c.c64 = calloc(2 * n, 8);
    c.c32 = calloc(2 * n, 4);
    emit("c_i64", measure(poly64_body, &c));
    emit("c_i32", measure(poly32_body, &c));
  } else if (!strcmp(g_case, "maxel")) {
    c.a = bytes(n * n, 1);
    c.b = bytes(n * n, 1);
    c.bt = malloc(n * n);
    for (long i = 0; i < n; i++)
      for (long j = 0; j < n; j++) c.bt[j * n + i] = c.b[i * n + j];
    c.c32 = calloc(n * n, 4);
    emit("c_rows", measure(maxel_rows_body, &c));
    emit("c_dot", measure(maxel_dot_body, &c));
  } else if (!strcmp(g_case, "fir")) {
    c.a = bytes(n + 16, 255);
    c.h = malloc(32);
    for (int k = 0; k < 16; k++) c.h[k] = (int16_t)(rnd() & 0xffff);
    c.c32 = calloc(n, 4);
    emit("c", measure(fir_body, &c));
  } else if (!strcmp(g_case, "conv2d")) {
    c.a = bytes(n * n, 255);
    c.h = malloc(18);
    for (int k = 0; k < 9; k++) c.h[k] = (int16_t)(rnd() % 512) - 256;
    c.c32 = calloc((n - 2) * (n - 2), 4);
    emit("c", measure(conv2d_body, &c));
  } else {
    fprintf(stderr, "unknown case %s\n", g_case);
    return 2;
  }
  return 0;
}
