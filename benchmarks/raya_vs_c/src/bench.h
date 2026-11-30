// Shared timing + checksum helpers for the C and C++ versions.
// Each program prints "CHECK <value...>" and "NS <kernel nanoseconds>".
#pragma once
#include <stdint.h>
#include <time.h>
#if defined(__APPLE__)
static inline uint64_t now_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
static inline uint64_t now_ns(void) {
  static LARGE_INTEGER f;
  LARGE_INTEGER t;
  if (!f.QuadPart) QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&t);
  return (uint64_t)((t.QuadPart / f.QuadPart) * 1000000000ULL + (t.QuadPart % f.QuadPart) * 1000000000ULL / f.QuadPart);
}
#else
static inline uint64_t now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}
#endif
static inline uint64_t fnv1a_bytes(uint64_t h, const unsigned char *p, uint64_t n) {
  for (uint64_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
  return h;
}
#define FNV_OFFSET 14695981039346656037ULL
