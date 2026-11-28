// Hash-map heavy, idiomatic C++20: std::unordered_map<uint64_t, uint64_t> (default hash, no reserve).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include "bench.h"
int main(int argc, char **argv) {
  long n = argc > 1 ? std::atol(argv[1]) : 2000000;
  std::unordered_map<uint64_t, uint64_t> m;
  auto t0 = now_ns();
  uint64_t x = 88172645463325252ULL;
  auto next = [&x] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; };
  for (long i = 0; i < n; i++) m[next() & 0xffffffffffffULL] = (uint64_t)i;
  x = 88172645463325252ULL;
  for (long i = 0; i < n; i++) m[next() & 0xffffffffffffULL] += 3;
  uint64_t sum = 0, hits = 0; x = 88172645463325252ULL;
  for (long i = 0; i < 2 * n; i++) {
    uint64_t r = next(), k = (i & 1) ? (r & 0xffffffffffffULL) | 0x1000000000000ULL : (r & 0xffffffffffffULL);
    if (auto it = m.find(k); it != m.end()) { sum += it->second; hits++; }
  }
  auto t1 = now_ns();
  std::printf("CHECK %llu %llu %llu\nNS %llu\n", (unsigned long long)m.size(), (unsigned long long)hits, (unsigned long long)sum, (unsigned long long)(t1 - t0));
}
