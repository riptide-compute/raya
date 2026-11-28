// All pairs of n integer 3D vectors: count pairs at most 45 degrees apart. Idiomatic C++20: a Vec3 struct in a
// std::vector, std::acos / std::sqrt for "trig", exact int64 test for "rational". One thread.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <vector>
#include "bench.h"
struct Vec3 { int x, y, z; };
int main(int argc, char **argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 4000;
  const bool rational = argc > 2 && !std::strcmp(argv[2], "rational");
  std::vector<Vec3> v;
  uint64_t s = 0x9E3779B97F4A7C15ULL;
  auto next = [&s] { s = s * 6364136223846793005ULL + 1442695040888963407ULL; return (int)((s >> 33) % 41) - 20; };
  while ((int)v.size() < n) { int a = next(), b = next(), c = next(); if (a || b || c) v.push_back({a, b, c}); }
  long count = 0;
  auto t0 = now_ns();
  if (rational) {
    std::vector<int64_t> q(n);
    for (int i = 0; i < n; i++) q[i] = (int64_t)v[i].x * v[i].x + (int64_t)v[i].y * v[i].y + (int64_t)v[i].z * v[i].z;
    for (int i = 0; i < n; i++)
      for (int j = i + 1; j < n; j++) {
        const int64_t d = (int64_t)v[i].x * v[j].x + (int64_t)v[i].y * v[j].y + (int64_t)v[i].z * v[j].z;
        count += d >= 0 && 2 * d * d >= q[i] * q[j];
      }
  } else {
    std::vector<double> len(n);
    for (int i = 0; i < n; i++) len[i] = std::sqrt((double)v[i].x * v[i].x + (double)v[i].y * v[i].y + (double)v[i].z * v[i].z);
    constexpr double quarter = std::numbers::pi / 4;
    for (int i = 0; i < n; i++)
      for (int j = i + 1; j < n; j++) {
        const double d = (double)v[i].x * v[j].x + (double)v[i].y * v[j].y + (double)v[i].z * v[j].z;
        count += std::acos(d / (len[i] * len[j])) <= quarter;
      }
  }
  auto t1 = now_ns();
  std::printf("CHECK %ld\nNS %llu\n", count, (unsigned long long)(t1 - t0));
}
