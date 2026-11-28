// Hash-map heavy: insert n keys (64-bit, xorshift stream), update each, then look up 2n keys (half absent).
// C has no standard hash map: hand-written open addressing, linear probing, power-of-two table grown at 1/2 load.
#include <stdio.h>
#include <stdlib.h>
#include "bench.h"
typedef struct { uint64_t *k, *v; unsigned char *used; uint64_t cap, n; } Map;
static inline uint64_t mix(uint64_t x) { x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; return x; }
static void put(Map *m, uint64_t k, uint64_t v);
static void grow(Map *m) {
  Map o = *m; m->cap = o.cap ? o.cap * 2 : 16; m->n = 0;
  m->k = malloc(m->cap * 8); m->v = malloc(m->cap * 8); m->used = calloc(m->cap, 1);
  for (uint64_t i = 0; i < o.cap; i++) if (o.used[i]) put(m, o.k[i], o.v[i]);
  free(o.k); free(o.v); free(o.used);
}
static uint64_t *slot(Map *m, uint64_t k, int *found) {
  uint64_t i = mix(k) & (m->cap - 1);
  while (m->used[i]) { if (m->k[i] == k) { *found = 1; return &m->v[i]; } i = (i + 1) & (m->cap - 1); }
  *found = 0; return &m->v[i];
}
static void put(Map *m, uint64_t k, uint64_t v) {
  if (2 * (m->n + 1) > m->cap) grow(m);
  int f; uint64_t *p = slot(m, k, &f);
  if (!f) { uint64_t i = (uint64_t)(p - m->v); m->used[i] = 1; m->k[i] = k; m->n++; }
  *p = v;
}
int main(int argc, char **argv) {
  long n = argc > 1 ? atol(argv[1]) : 2000000;
  Map m = {0};
  uint64_t t0 = now_ns();
  uint64_t x = 88172645463325252ULL;
  for (long i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; put(&m, x & 0xffffffffffffULL, (uint64_t)i); }
  x = 88172645463325252ULL;
  for (long i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; int f; uint64_t *p = slot(&m, x & 0xffffffffffffULL, &f); *p += 3; }
  uint64_t sum = 0, hits = 0; x = 88172645463325252ULL;
  for (long i = 0; i < 2 * n; i++) {
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    uint64_t k = (i & 1) ? (x & 0xffffffffffffULL) | 0x1000000000000ULL : (x & 0xffffffffffffULL);
    int f; uint64_t *p = slot(&m, k, &f);
    if (f) { sum += *p; hits++; }
  }
  uint64_t t1 = now_ns();
  printf("CHECK %llu %llu %llu\nNS %llu\n", (unsigned long long)m.n, (unsigned long long)hits, (unsigned long long)sum, (unsigned long long)(t1 - t0));
}
