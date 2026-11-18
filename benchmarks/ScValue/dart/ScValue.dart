// Raya (SP-002) benchmark: a loop-carried 3-double value. With
// @pragma('raya:value') the loop must not allocate (0 scavenges under
// dartaotruntime --verbose-gc); without it, stock Dart allocates per step.
//
// Raya 3.13.7, AOT, Apple M-series, 50M steps (2026-11-13):
//   plain final class (stock)            1526 scavenges  ~900 ms
//   raya:value, --no-raya-value-phi-splitting 763 scavenges  ~350 ms (inlining only)
//   raya:value (SP-002)                       0 scavenges   ~45 ms

@pragma('raya:value')
final class V3 {
  const V3(this.x, this.y, this.z);
  final double x, y, z;
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
  V3 scale(double s) => V3(x * s, y * s, z * s);
  double dot(V3 o) => x * o.x + y * o.y + z * o.z;
}
@pragma('vm:prefer-inline')
V3 step(V3 p, V3 v, double dt) => p + v.scale(dt);
double run(int n) {
  var p = const V3(0, 0, 0);
  const v = V3(1, 2, 3);
  var acc = 0.0;
  for (var i = 0; i < n; i++) {
    p = step(p, v, 1e-6);
    acc += p.dot(v);
  }
  return acc;
}
void main() { final sw = Stopwatch()..start(); final r = run(50000000); print('RayaValue(RunTime): ${sw.elapsedMilliseconds} ms $r'); }
