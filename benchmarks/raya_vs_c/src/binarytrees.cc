// binary-trees, idiomatic C++20: std::unique_ptr children (new/delete underneath), one thread.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include "bench.h"
struct Node {
  std::unique_ptr<Node> l, r;
  long check() const { return 1 + (l ? l->check() + r->check() : 0); }
};
static std::unique_ptr<Node> make(int d) {
  auto n = std::make_unique<Node>();
  if (d > 0) { n->l = make(d - 1); n->r = make(d - 1); }
  return n;
}
int main(int argc, char **argv) {
  int maxd = argc > 1 ? std::atoi(argv[1]) : 18;
  if (maxd < 6) maxd = 6;
  auto t0 = now_ns();
  uint64_t h = FNV_OFFSET;
  h = (h ^ (uint64_t)make(maxd + 1)->check()) * 1099511628211ULL;
  auto longlived = make(maxd);
  for (int d = 4; d <= maxd; d += 2) {
    long it = 1L << (maxd - d + 4), sum = 0;
    for (long i = 0; i < it; i++) sum += make(d)->check();
    h = (h ^ (uint64_t)sum) * 1099511628211ULL;
  }
  h = (h ^ (uint64_t)longlived->check()) * 1099511628211ULL;
  longlived.reset();
  auto t1 = now_ns();
  std::printf("CHECK %llu\nNS %llu\n", (unsigned long long)h, (unsigned long long)(t1 - t0));
}
