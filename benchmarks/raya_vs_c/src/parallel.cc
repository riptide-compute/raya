// Parallel mandelbrot, idiomatic C++20: std::jthread workers, rows interleaved, one shared std::vector.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include "bench.h"
int main(int argc, char **argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 8000, W = argc > 2 ? std::atoi(argv[2]) : 8, rowBytes = (n + 7) / 8;
  std::vector<uint8_t> out(static_cast<size_t>(rowBytes) * n);
  auto t0 = now_ns();
  {
    std::vector<std::jthread> pool;
    for (int w = 0; w < W; w++)
      pool.emplace_back([&, w] {
        for (int y = w; y < n; y += W) {
          const double ci = 2.0 * y / n - 1.0;
          for (int x = 0; x < n; x++) {
            const double cr = 2.0 * x / n - 1.5;
            double zr = 0, zi = 0, tr = 0, ti = 0;
            for (int i = 0; i < 50 && tr + ti <= 4.0; i++) { zi = 2.0 * zr * zi + ci; zr = tr - ti + cr; tr = zr * zr; ti = zi * zi; }
            if (tr + ti <= 4.0) out[y * rowBytes + (x >> 3)] |= static_cast<uint8_t>(0x80 >> (x & 7));
          }
        }
      });
  }
  auto t1 = now_ns();
  std::printf("CHECK %llu\nNS %llu\n", (unsigned long long)fnv1a_bytes(FNV_OFFSET, out.data(), out.size()), (unsigned long long)(t1 - t0));
}
