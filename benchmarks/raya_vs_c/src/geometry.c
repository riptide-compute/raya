// All pairs of n integer 3D vectors (coordinates in [-20, 20]): count pairs whose angle is at most 45 degrees.
// impl "trig": the classic way: lengths with sqrt, angle = acos(dot / (|a| |b|)), compare with pi/4.
// impl "rational": the same question as an exact integer test: dot >= 0 and 2 dot^2 >= Q(a) Q(b)
//   (sin^2 of the angle = 1 - dot^2 / (Q(a) Q(b)) <= 1/2; Q = squared length). One thread.
#define _USE_MATH_DEFINES  // M_PI from the Windows CRT
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bench.h"
int main(int argc, char **argv) {
  int n = argc > 1 ? atoi(argv[1]) : 4000;
  int rational = argc > 2 && !strcmp(argv[2], "rational");
  int *x = malloc(n * 4), *y = malloc(n * 4), *z = malloc(n * 4);
  uint64_t s = 0x9E3779B97F4A7C15ULL;
  for (int i = 0; i < n;) {
    s = s * 6364136223846793005ULL + 1442695040888963407ULL; int a = (int)((s >> 33) % 41) - 20;
    s = s * 6364136223846793005ULL + 1442695040888963407ULL; int b = (int)((s >> 33) % 41) - 20;
    s = s * 6364136223846793005ULL + 1442695040888963407ULL; int c = (int)((s >> 33) % 41) - 20;
    if (a || b || c) { x[i] = a; y[i] = b; z[i] = c; i++; }
  }
  long count = 0;
  uint64_t t0 = now_ns();
  if (rational) {
    long *q = malloc(n * 8);
    for (int i = 0; i < n; i++) q[i] = (long)x[i] * x[i] + (long)y[i] * y[i] + (long)z[i] * z[i];
    for (int i = 0; i < n; i++)
      for (int j = i + 1; j < n; j++) {
        long d = (long)x[i] * x[j] + (long)y[i] * y[j] + (long)z[i] * z[j];
        count += d >= 0 && 2 * d * d >= q[i] * q[j];
      }
  } else {
    double *len = malloc(n * 8);
    for (int i = 0; i < n; i++) len[i] = sqrt((double)x[i] * x[i] + (double)y[i] * y[i] + (double)z[i] * z[i]);
    const double quarter = M_PI / 4;
    for (int i = 0; i < n; i++)
      for (int j = i + 1; j < n; j++) {
        double d = (double)x[i] * x[j] + (double)y[i] * y[j] + (double)z[i] * z[j];
        count += acos(d / (len[i] * len[j])) <= quarter;
      }
  }
  uint64_t t1 = now_ns();
  printf("CHECK %ld\nNS %llu\n", count, (unsigned long long)(t1 - t0));
}
