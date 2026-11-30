// Parallel mandelbrot (same pixels as mandelbrot.c), n x n, rows interleaved over W pthreads writing one shared buffer
// (Windows threads on Windows).
#include <stdio.h>
#include <stdlib.h>
#include "bench.h"
#if defined(_WIN32)
#include <process.h>
typedef HANDLE pthread_t;
typedef struct { void *(*fn)(void *); void *arg; } thread_start;
static unsigned __stdcall thread_entry(void *p) { thread_start *s = p; s->fn(s->arg); free(s); return 0; }
static int pthread_create(pthread_t *t, void *attr, void *(*fn)(void *), void *arg) {
  (void)attr; thread_start *s = malloc(sizeof *s); s->fn = fn; s->arg = arg;
  *t = (HANDLE)_beginthreadex(NULL, 0, thread_entry, s, 0, NULL); return *t ? 0 : 1;
}
static int pthread_join(pthread_t t, void **ret) { (void)ret; WaitForSingleObject(t, INFINITE); CloseHandle(t); return 0; }
#else
#include <pthread.h>
#endif
static int n, W, rowBytes; static unsigned char *out;
static void *work(void *arg) {
  long w = (long)(intptr_t)arg;
  for (int y = (int)w; y < n; y += W) {
    double ci = 2.0 * y / n - 1.0;
    for (int x = 0; x < n; x++) {
      double cr = 2.0 * x / n - 1.5, zr = 0, zi = 0, tr = 0, ti = 0;
      for (int i = 0; i < 50 && tr + ti <= 4.0; i++) { zi = 2.0 * zr * zi + ci; zr = tr - ti + cr; tr = zr * zr; ti = zi * zi; }
      if (tr + ti <= 4.0) out[y * rowBytes + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
    }
  }
  return NULL;
}
int main(int argc, char **argv) {
  n = argc > 1 ? atoi(argv[1]) : 8000; W = argc > 2 ? atoi(argv[2]) : 8; rowBytes = (n + 7) / 8;
  out = calloc((size_t)rowBytes * n, 1);
  pthread_t th[256];
  uint64_t t0 = now_ns();
  for (long w = 0; w < W; w++) pthread_create(&th[w], NULL, work, (void *)(intptr_t)w);
  for (int w = 0; w < W; w++) pthread_join(th[w], NULL);
  uint64_t t1 = now_ns();
  printf("CHECK %llu\nNS %llu\n", (unsigned long long)fnv1a_bytes(FNV_OFFSET, out, (uint64_t)rowBytes * n), (unsigned long long)(t1 - t0));
}
