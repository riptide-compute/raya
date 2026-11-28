// n-body, idiomatic C++20 (std::array of structs, range-for), scalar.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "bench.h"
constexpr double PI = 3.141592653589793, SOLAR_MASS = 4 * PI * PI, DPY = 365.24;
struct Body { double x, y, z, vx, vy, vz, mass; };
static std::array<Body, 5> bodies{{
  {0, 0, 0, 0, 0, 0, SOLAR_MASS},
  {4.84143144246472090e+00, -1.16032004402742839e+00, -1.03622044471123109e-01, 1.66007664274403694e-03 * DPY,
   7.69901118419740425e-03 * DPY, -6.90460016972063023e-05 * DPY, 9.54791938424326609e-04 * SOLAR_MASS},
  {8.34336671824457987e+00, 4.12479856412430479e+00, -4.03523417114321381e-01, -2.76742510726862411e-03 * DPY,
   4.99852801234917238e-03 * DPY, 2.30417297573763929e-05 * DPY, 2.85885980666130812e-04 * SOLAR_MASS},
  {1.28943695621391310e+01, -1.51111514016986312e+01, -2.23307578892655734e-01, 2.96460137564761618e-03 * DPY,
   2.37847173959480950e-03 * DPY, -2.96589568540237556e-05 * DPY, 4.36624404335156298e-05 * SOLAR_MASS},
  {1.53796971148509165e+01, -2.59193146099879641e+01, 1.79258772950371181e-01, 2.68067772490389322e-03 * DPY,
   1.62824170038242295e-03 * DPY, -9.51592254519715870e-05 * DPY, 5.15138902046611451e-05 * SOLAR_MASS}}};
static void offset_momentum() {
  double px = 0, py = 0, pz = 0;
  for (auto &b : bodies) { px += b.vx * b.mass; py += b.vy * b.mass; pz += b.vz * b.mass; }
  bodies[0].vx = -px / SOLAR_MASS; bodies[0].vy = -py / SOLAR_MASS; bodies[0].vz = -pz / SOLAR_MASS;
}
static double energy() {
  double e = 0;
  for (size_t i = 0; i < bodies.size(); i++) {
    const auto &b = bodies[i];
    e += 0.5 * b.mass * (b.vx * b.vx + b.vy * b.vy + b.vz * b.vz);
    for (size_t j = i + 1; j < bodies.size(); j++) {
      const auto &c = bodies[j];
      double dx = b.x - c.x, dy = b.y - c.y, dz = b.z - c.z;
      e -= b.mass * c.mass / std::sqrt(dx * dx + dy * dy + dz * dz);
    }
  }
  return e;
}
static void advance(double dt) {
  for (size_t i = 0; i < bodies.size(); i++) {
    auto &b = bodies[i];
    for (size_t j = i + 1; j < bodies.size(); j++) {
      auto &c = bodies[j];
      double dx = b.x - c.x, dy = b.y - c.y, dz = b.z - c.z;
      double d2 = dx * dx + dy * dy + dz * dz;
      double mag = dt / (d2 * std::sqrt(d2));
      b.vx -= dx * c.mass * mag; b.vy -= dy * c.mass * mag; b.vz -= dz * c.mass * mag;
      c.vx += dx * b.mass * mag; c.vy += dy * b.mass * mag; c.vz += dz * b.mass * mag;
    }
  }
  for (auto &b : bodies) { b.x += dt * b.vx; b.y += dt * b.vy; b.z += dt * b.vz; }
}
int main(int argc, char **argv) {
  int n = argc > 1 ? std::atoi(argv[1]) : 10000000;
  offset_momentum();
  double e0 = energy();
  auto t0 = now_ns();
  for (int i = 0; i < n; i++) advance(0.01);
  auto t1 = now_ns();
  std::printf("CHECKF %.9f %.9f\nNS %llu\n", e0, energy(), (unsigned long long)(t1 - t0));
}
