// spectral-norm, idiomatic C++20 (std::vector, lambdas), scalar, one thread.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "bench.h"
static inline double A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
int main(int argc, char **argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 3000;
  std::vector<double> u(n, 1.0), v(n), tmp(n);
  auto mulAv = [n](const std::vector<double> &x, std::vector<double> &out) {
    for (int i = 0; i < n; i++) { double s = 0; for (int j = 0; j < n; j++) s += A(i, j) * x[j]; out[i] = s; }
  };
  auto mulAtv = [n](const std::vector<double> &x, std::vector<double> &out) {
    for (int i = 0; i < n; i++) { double s = 0; for (int j = 0; j < n; j++) s += A(j, i) * x[j]; out[i] = s; }
  };
  auto mulAtAv = [&](const std::vector<double> &x, std::vector<double> &out) { mulAv(x, tmp); mulAtv(tmp, out); };
  auto t0 = now_ns();
  for (int i = 0; i < 10; i++) { mulAtAv(u, v); mulAtAv(v, u); }
  double vBv = 0, vv = 0;
  for (int i = 0; i < n; i++) { vBv += u[i] * v[i]; vv += v[i] * v[i]; }
  double r = std::sqrt(vBv / vv);
  auto t1 = now_ns();
  std::printf("CHECKF %.9f\nNS %llu\n", r, (unsigned long long)(t1 - t0));
}
