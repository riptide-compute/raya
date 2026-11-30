// Matrix multiply C = A·B (row-major, n x n). Modes f32, f64, i8 (int8 inputs, exact int32 result).
// impl "loops": plain C, i-k-j order so clang -O3 vectorizes the inner loop (NEON), one thread.
// impl "accelerate": Apple Accelerate cblas_sgemm / cblas_dgemm (default threading; VECLIB_MAXIMUM_THREADS to pin).
// Accelerate's BLAS has no int8 GEMM, so i8 is loops only. Off Apple there is no Accelerate: "accelerate" fails.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#define ACCELERATE_NEW_LAPACK
#include <Accelerate/Accelerate.h>
#define HAVE_ACCELERATE 1
#else
#define HAVE_ACCELERATE 0
#define CblasRowMajor 0
#define CblasNoTrans 0
static void no_blas(void) { fprintf(stderr, "matmul: Accelerate is macOS only\n"); exit(2); }
#define cblas_sgemm(...) no_blas()
#define cblas_dgemm(...) no_blas()
#endif
#include "bench.h"
static int va(long long i) { return (int)((i * 7919) % 255) - 127; }
static int vb(long long i) { return (int)((i * 104729 + 13) % 255) - 127; }
static void dump(const void *p, size_t bytes) {
  const char *path = getenv("BENCH_DUMP"); if (!path) return;
  FILE *f = fopen(path, "wb"); fwrite(p, 1, bytes, f); fclose(f);
}
int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "f32", *impl = argc > 3 ? argv[3] : "loops";
  long n = argc > 2 ? atol(argv[2]) : 1024, nn = n * n;
  int acc = !strcmp(impl, "accelerate");
  if (acc && !HAVE_ACCELERATE) { fprintf(stderr, "matmul: Accelerate is macOS only\n"); return 2; }
  int reps = argc > 4 ? atoi(argv[4]) : 1;  // library calls: 1 warm-up + reps timed calls, NS = mean per call
  uint64_t t0, t1;
  if (!strcmp(mode, "i8")) {
    int8_t *a = malloc(nn), *b = malloc(nn); int32_t *c = calloc(nn, 4);
    for (long i = 0; i < nn; i++) { a[i] = (int8_t)va(i); b[i] = (int8_t)vb(i); }
    t0 = now_ns();
    for (long i = 0; i < n; i++) {
      int32_t *restrict ci = c + i * n;
      for (long k = 0; k < n; k++) { int32_t aik = a[i * n + k]; const int8_t *restrict bk = b + k * n; for (long j = 0; j < n; j++) ci[j] += aik * bk[j]; }
    }
    t1 = now_ns();
    long long s = 0; for (long i = 0; i < nn; i++) s += c[i];
    printf("CHECK %lld %llu\n", s, (unsigned long long)fnv1a_bytes(FNV_OFFSET, (unsigned char *)c, nn * 4));
    dump(c, nn * 4);
  } else if (!strcmp(mode, "f64")) {
    double *a = malloc(nn * 8), *b = malloc(nn * 8), *c = calloc(nn, 8);
    for (long i = 0; i < nn; i++) { a[i] = va(i) / 127.0; b[i] = vb(i) / 127.0; }
    t0 = now_ns();
    if (acc) {
      cblas_dgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, (int)n, (int)n, (int)n, 1.0, a, (int)n, b, (int)n, 0.0, c, (int)n);
      t0 = now_ns();
      for (int r = 0; r < reps; r++) cblas_dgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, (int)n, (int)n, (int)n, 1.0, a, (int)n, b, (int)n, 0.0, c, (int)n);
      t1 = now_ns(); t1 = t0 + (t1 - t0) / reps;
    } else for (long i = 0; i < n; i++) { double *restrict ci = c + i * n; for (long k = 0; k < n; k++) { double aik = a[i * n + k]; const double *restrict bk = b + k * n; for (long j = 0; j < n; j++) ci[j] += aik * bk[j]; } }
    if (!acc) t1 = now_ns();
    double s = 0, sa = 0; for (long i = 0; i < nn; i++) { s += c[i] * c[i]; sa += c[i] < 0 ? -c[i] : c[i]; }
    printf("CHECKF %.6e %.6e\n", s, sa);
    dump(c, nn * 8);
  } else {
    float *a = malloc(nn * 4), *b = malloc(nn * 4), *c = calloc(nn, 4);
    for (long i = 0; i < nn; i++) { a[i] = (float)(va(i) / 127.0); b[i] = (float)(vb(i) / 127.0); }
    t0 = now_ns();
    if (acc) {
      cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, (int)n, (int)n, (int)n, 1.0f, a, (int)n, b, (int)n, 0.0f, c, (int)n);
      t0 = now_ns();
      for (int r = 0; r < reps; r++) cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, (int)n, (int)n, (int)n, 1.0f, a, (int)n, b, (int)n, 0.0f, c, (int)n);
      t1 = now_ns(); t1 = t0 + (t1 - t0) / reps;
    } else for (long i = 0; i < n; i++) { float *restrict ci = c + i * n; for (long k = 0; k < n; k++) { float aik = a[i * n + k]; const float *restrict bk = b + k * n; for (long j = 0; j < n; j++) ci[j] += aik * bk[j]; } }
    if (!acc) t1 = now_ns();
    double s = 0, sa = 0; for (long i = 0; i < nn; i++) { s += (double)c[i] * c[i]; sa += c[i] < 0 ? -c[i] : c[i]; }
    printf("CHECKF %.6e %.6e\n", s, sa);
    dump(c, nn * 4);
  }
  printf("NS %llu\n", (unsigned long long)(t1 - t0));
}
