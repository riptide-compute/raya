// binary-trees, plain C: malloc/free per node, one thread.
#include <stdio.h>
#include <stdlib.h>
#include "bench.h"
typedef struct Node { struct Node *l, *r; } Node;
static Node *make(int d) {
  Node *n = malloc(sizeof(Node));
  if (d > 0) { n->l = make(d - 1); n->r = make(d - 1); } else { n->l = n->r = NULL; }
  return n;
}
static long check(const Node *n) { return 1 + (n->l ? check(n->l) + check(n->r) : 0); }
static void del(Node *n) { if (n->l) { del(n->l); del(n->r); } free(n); }
int main(int argc, char **argv) {
  int maxd = argc > 1 ? atoi(argv[1]) : 18;
  if (maxd < 6) maxd = 6;
  uint64_t t0 = now_ns();
  uint64_t h = FNV_OFFSET;
  Node *s = make(maxd + 1); long c = check(s); del(s);
  h = (h ^ (uint64_t)c) * 1099511628211ULL;
  Node *longlived = make(maxd);
  for (int d = 4; d <= maxd; d += 2) {
    long it = 1L << (maxd - d + 4), sum = 0;
    for (long i = 0; i < it; i++) { Node *t = make(d); sum += check(t); del(t); }
    h = (h ^ (uint64_t)sum) * 1099511628211ULL;
  }
  c = check(longlived); del(longlived);
  h = (h ^ (uint64_t)c) * 1099511628211ULL;
  uint64_t t1 = now_ns();
  printf("CHECK %llu\nNS %llu\n", (unsigned long long)h, (unsigned long long)(t1 - t0));
}
