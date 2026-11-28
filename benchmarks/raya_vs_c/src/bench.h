// Shared timing + checksum helpers for the C and C++ versions.
// Each program prints "CHECK <value...>" and "NS <kernel nanoseconds>".
#pragma once
#include <stdint.h>
#include <time.h>
static inline uint64_t now_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
static inline uint64_t fnv1a_bytes(uint64_t h, const unsigned char *p, uint64_t n) {
  for (uint64_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
  return h;
}
#define FNV_OFFSET 14695981039346656037ULL
