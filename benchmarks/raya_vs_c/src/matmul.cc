// Matrix multiply, idiomatic C++20 loops: std::vector, templated element/accumulator types, i-k-j order
// (clang -O3 vectorizes), one thread. Modes f32, f64, i8 (exact int32 result).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "bench.h"
static int va(long long i) { return (int)((i * 7919) % 255) - 127; }
static int vb(long long i) { return (int)((i * 104729 + 13) % 255) - 127; }
template <class T, class Acc> static uint64_t run(long n, std::vector<Acc> &c, T scale_div) {
  std::vector<T> a(n * n), b(n * n);
  for (long i = 0; i < n * n; i++) { a[i] = (T)(va(i) / scale_div); b[i] = (T)(vb(i) / scale_div); }
  auto t0 = now_ns();
  for (long i = 0; i < n; i++)
    for (long k = 0; k < n; k++) {
      const Acc aik = a[i * n + k];
      const T *__restrict bk = &b[k * n];
      Acc *__restrict ci = &c[i * n];
      for (long j = 0; j < n; j++) ci[j] += aik * bk[j];
    }
  return now_ns() - t0;
}
int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "f32";
  long n = argc > 2 ? std::atol(argv[2]) : 1024;
  uint64_t ns;
  if (!std::strcmp(mode, "i8")) {
    std::vector<int32_t> c(n * n);
    ns = run<int8_t, int32_t>(n, c, 1);
    long long s = 0; for (auto v : c) s += v;
    std::printf("CHECK %lld %llu\n", s, (unsigned long long)fnv1a_bytes(FNV_OFFSET, (const unsigned char *)c.data(), c.size() * 4));
  } else if (!std::strcmp(mode, "f64")) {
    std::vector<double> c(n * n);
    ns = run<double, double>(n, c, 127.0);
    double s = 0, sa = 0; for (auto v : c) { s += v * v; sa += v < 0 ? -v : v; }
    std::printf("CHECKF %.6e %.6e\n", s, sa);
  } else {
    std::vector<float> c(n * n);
    ns = run<float, float>(n, c, 127.0);
    double s = 0, sa = 0; for (auto v : c) { s += (double)v * v; sa += v < 0 ? -v : v; }
    std::printf("CHECKF %.6e %.6e\n", s, sa);
  }
  std::printf("NS %llu\n", (unsigned long long)ns);
}
