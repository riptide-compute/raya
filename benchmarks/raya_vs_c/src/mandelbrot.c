// mandelbrot (Benchmarks Game output: 1 bit per pixel, 50 iterations, |z| > 2), plain scalar C, one thread.
#include <stdio.h>
#include <stdlib.h>
#include "bench.h"
int main(int argc, char **argv) {
  int n = argc > 1 ? atoi(argv[1]) : 4000;
  int rowBytes = (n + 7) / 8;
  unsigned char *out = calloc((size_t)rowBytes * n, 1);
  uint64_t t0 = now_ns();
  for (int y = 0; y < n; y++) {
    double ci = 2.0 * y / n - 1.0;
    for (int x = 0; x < n; x++) {
      double cr = 2.0 * x / n - 1.5, zr = 0, zi = 0, tr = 0, ti = 0;
      int i = 0;
      for (; i < 50 && tr + ti <= 4.0; i++) { zi = 2.0 * zr * zi + ci; zr = tr - ti + cr; tr = zr * zr; ti = zi * zi; }
      if (tr + ti <= 4.0) out[y * rowBytes + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
    }
  }
  uint64_t t1 = now_ns();
  printf("CHECK %llu\nNS %llu\n", (unsigned long long)fnv1a_bytes(FNV_OFFSET, out, (uint64_t)rowBytes * n), (unsigned long long)(t1 - t0));
}
