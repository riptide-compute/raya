// fannkuch-redux, idiomatic C++20 (std::array, std::reverse, std::rotate), one thread.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include "bench.h"
int main(int argc, char **argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 11;
  std::array<int, 16> perm{}, perm1{}, count{};
  int maxFlips = 0, checksum = 0, permCount = 0, r = n;
  for (int i = 0; i < n; i++) perm1[i] = i;
  auto t0 = now_ns();
  for (;;) {
    while (r != 1) { count[r - 1] = r; r--; }
    perm = perm1;
    int flips = 0;
    for (int k; (k = perm[0]) != 0; flips++) std::reverse(perm.begin(), perm.begin() + k + 1);
    maxFlips = std::max(maxFlips, flips);
    checksum += (permCount % 2 == 0) ? flips : -flips;
    for (;;) {
      if (r == n) goto done;
      std::rotate(perm1.begin(), perm1.begin() + 1, perm1.begin() + r + 1);
      if (--count[r] > 0) break;
      r++;
    }
    permCount++;
  }
done:;
  auto t1 = now_ns();
  std::printf("CHECK %d %d\nNS %llu\n", checksum, maxFlips, (unsigned long long)(t1 - t0));
}
