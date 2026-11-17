// Raya (SP-002, B3) benchmark: a loop-carried value that escapes after the
// loop (it is returned). Before re-materialization the escaping phi was left
// alone and every step allocated; now the loop runs on field phis and the
// value is allocated once, where it escapes. Needs its own `==` (identity is
// unspecified for value classes).
//
//   dart compile exe benchmarks/RayaValue/dart/RayaValueEscape.dart
//   ./RayaValueEscape.exe; add --no-raya-value-rematerialize to gen_snapshot to compare

@pragma('raya:value')
final class E3 {
  const E3(this.x, this.y, this.z);
  final double x, y, z;
  E3 operator +(E3 o) => E3(x + o.x, y + o.y, z + o.z);
  E3 scale(double s) => E3(x * s, y * s, z * s);
  @override
  bool operator ==(Object o) => o is E3 && o.x == x && o.y == y && o.z == z;
  @override
  int get hashCode => Object.hash(x, y, z);
}

@pragma('vm:never-inline')
E3 integrate(int n) {
  var p = const E3(0, 0, 0);
  const v = E3(1, 2, 3);
  for (var i = 0; i < n; i++) {
    p = p + v.scale(1e-6);
  }
  return p;
}

void main() {
  final sw = Stopwatch()..start();
  final r = integrate(50000000);
  print('RayaValueEscape(RunTime): ${sw.elapsedMilliseconds} ms ${r.x}');
}
