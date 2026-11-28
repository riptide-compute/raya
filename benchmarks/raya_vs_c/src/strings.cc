// String building, idiomatic C++20: std::string += with std::to_chars into a stack buffer. One thread.
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "bench.h"
int main(int argc, char **argv) {
  long n = argc > 1 ? std::atol(argv[1]) : 5000000;
  std::string s;
  auto t0 = now_ns();
  char t[24];
  for (long i = 0; i < n; i++) {
    s += "key";
    s.append(t, std::to_chars(t, t + 24, i).ptr);
    s += '=';
    s.append(t, std::to_chars(t, t + 24, i * 7).ptr);
    s += ';';
  }
  auto t1 = now_ns();
  std::printf("CHECK %zu %llu\nNS %llu\n", s.size(), (unsigned long long)fnv1a_bytes(FNV_OFFSET, (const unsigned char *)s.data(), s.size()), (unsigned long long)(t1 - t0));
}
