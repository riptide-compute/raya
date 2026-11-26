// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-005, #1099 VL3): the C side of
// runtime/tests/vm/dart/raya_ffi_value_test.ray. Each struct is the C layout
// of a `@pragma('raya:value')` class in that test (raya_layout.ray): fields in
// order at natural alignment, `@pragma('raya:f32')` doubles as float, int as
// int64_t, bool as one byte.

#include <stdbool.h>
#include <stdint.h>

#if defined(_WIN32)
#define RAYA_EXPORT __declspec(dllexport)
#else
#define RAYA_EXPORT __attribute__((visibility("default"))) __attribute__((used))
#endif

// final class Vec2 { final double x, y; }
typedef struct {
  double x;
  double y;
} RayaVec2;

// final class Particle {
//   final Vec2 pos; @pragma('raya:f32') final double mass;
//   final int id; final bool alive;
// }
typedef struct {
  RayaVec2 pos;
  float mass;
  int64_t id;
  bool alive;
} RayaParticle;

// final class F32Pair { @pragma('raya:f32') final double a, b; }
typedef struct {
  float a;
  float b;
} RayaF32Pair;

// final class Tagged { final int tag; final bool on; final F32Pair p; }
typedef struct {
  int64_t tag;
  bool on;
  RayaF32Pair p;
} RayaTagged;

RAYA_EXPORT RayaVec2 RayaVec2Add(RayaVec2 a, RayaVec2 b) {
  RayaVec2 r = {a.x + b.x, a.y + b.y};
  return r;
}

RAYA_EXPORT double RayaVec2Dot(RayaVec2 a, RayaVec2 b) {
  return a.x * b.x + a.y * b.y;
}

RAYA_EXPORT RayaParticle RayaParticleStep(RayaParticle p, double dt) {
  RayaParticle r;
  r.pos.x = p.pos.x + dt;
  r.pos.y = p.pos.y + 2 * dt;
  r.mass = p.mass * 0.5f;
  r.id = p.id + 1;
  r.alive = !p.alive;
  return r;
}

// Reads every field, so a wrong offset or size shows in the result.
RAYA_EXPORT double RayaParticleSum(RayaParticle p) {
  return p.pos.x + p.pos.y * 10 + (double)p.mass * 100 + (double)p.id * 1000 +
         (p.alive ? 10000 : 0);
}

RAYA_EXPORT RayaF32Pair RayaF32PairSwap(RayaF32Pair p) {
  RayaF32Pair r = {p.b, p.a};
  return r;
}

RAYA_EXPORT RayaTagged RayaTaggedFlip(RayaTagged t, int64_t add) {
  RayaTagged r;
  r.tag = t.tag + add;
  r.on = !t.on;
  r.p.a = t.p.b;
  r.p.b = t.p.a;
  return r;
}

RAYA_EXPORT int64_t RayaSizeOfParticle(void) {
  return (int64_t)sizeof(RayaParticle);
}

RAYA_EXPORT int64_t RayaSizeOfTagged(void) {
  return (int64_t)sizeof(RayaTagged);
}

// Callbacks: C calls a Dart function that takes and returns values.
RAYA_EXPORT RayaVec2 RayaCallVec2(RayaVec2 (*f)(RayaVec2), RayaVec2 a) {
  return f(f(a));
}

RAYA_EXPORT double RayaCallParticle(RayaParticle (*f)(RayaParticle, double),
                                    RayaParticle p) {
  return RayaParticleSum(f(p, 0.25));
}

RAYA_EXPORT void RayaCallVec2Listener(void (*f)(RayaVec2, int64_t),
                                      RayaVec2 a) {
  f(a, 7);
}
