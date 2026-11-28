// String building: append "key<i>=<i*7>;" for i < n into one growing buffer (realloc doubling, hand-written
// unsigned-to-decimal). Idiomatic fast C; snprintf would be slower. One thread.
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "bench.h"
typedef struct { char *p; size_t n, cap; } Buf;
static void put(Buf *b, const char *s, size_t n) {
  if (b->n + n > b->cap) { while (b->n + n > b->cap) b->cap = b->cap ? b->cap * 2 : 64; b->p = realloc(b->p, b->cap); }
  memcpy(b->p + b->n, s, n); b->n += n;
}
static void put_u(Buf *b, unsigned long v) {
  char t[24]; int i = 24;
  do { t[--i] = (char)('0' + v % 10); v /= 10; } while (v);
  put(b, t + i, (size_t)(24 - i));
}
int main(int argc, char **argv) {
  long n = argc > 1 ? atol(argv[1]) : 5000000;
  Buf b = {0};
  uint64_t t0 = now_ns();
  for (long i = 0; i < n; i++) { put(&b, "key", 3); put_u(&b, (unsigned long)i); put(&b, "=", 1); put_u(&b, (unsigned long)(i * 7)); put(&b, ";", 1); }
  uint64_t t1 = now_ns();
  printf("CHECK %zu %llu\nNS %llu\n", b.n, (unsigned long long)fnv1a_bytes(FNV_OFFSET, (unsigned char *)b.p, b.n), (unsigned long long)(t1 - t0));
}
