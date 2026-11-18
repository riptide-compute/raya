// Raya (SP-008) guarding test: @pragma('raya:simd') intrinsics. Each extension
// member below is the one package:raya_simd ships (same pragma, same Dart body).
// On arm64 Raya replaces calls with one SIMD instruction; elsewhere the body
// runs. Either way the result must equal the scalar reference: bit for bit,
// except fma, whose fallback rounds twice (documented in package:raya_simd).

import 'raya:typed_data';

import 'package:expect/expect.dart';

final _scratch = ByteData(32);

extension RayaFloat32x4Ops on Float32x4 {
  @pragma('raya:simd', 'f32x4.fma')
  Float32x4 fma(Float32x4 b, Float32x4 c) => Float32x4(
        x * b.x + c.x,
        y * b.y + c.y,
        z * b.z + c.z,
        w * b.w + c.w,
      );

  @pragma('raya:simd', 'f32x4.sum')
  double sum() {
    final s = this + shuffle(Float32x4.yxwz);
    return (s + s.shuffle(Float32x4.zwxy)).x;
  }

  @pragma('raya:simd', 'f32x4.dot')
  double dot(Float32x4 b) => (this * b).sum();

  @pragma('raya:simd', 'f32x4.minLane')
  double minLane() {
    final m = min(shuffle(Float32x4.zwxy));
    return m.min(m.shuffle(Float32x4.yxwz)).x;
  }

  @pragma('raya:simd', 'f32x4.maxLane')
  double maxLane() {
    final m = max(shuffle(Float32x4.zwxy));
    return m.max(m.shuffle(Float32x4.yxwz)).x;
  }

  @pragma('raya:simd', 'f32x4.floor')
  Float32x4 floor() => Float32x4(x.floorToDouble(), y.floorToDouble(), z.floorToDouble(), w.floorToDouble());

  @pragma('raya:simd', 'f32x4.ceil')
  Float32x4 ceil() => Float32x4(x.ceilToDouble(), y.ceilToDouble(), z.ceilToDouble(), w.ceilToDouble());

  @pragma('raya:simd', 'f32x4.truncate')
  Float32x4 truncate() =>
      Float32x4(x.truncateToDouble(), y.truncateToDouble(), z.truncateToDouble(), w.truncateToDouble());

  @pragma('raya:simd', 'f32x4.round')
  Float32x4 round() => Float32x4(x.roundToDouble(), y.roundToDouble(), z.roundToDouble(), w.roundToDouble());

  @pragma('raya:simd', 'f32x4.toInt32x4Truncated')
  Int32x4 toInt32x4Truncated() => Int32x4(_sat(x), _sat(y), _sat(z), _sat(w));
}

int _sat(double v) => v.isNaN
    ? 0
    : v >= 2147483647.0
        ? 0x7fffffff
        : v <= -2147483648.0
            ? -0x80000000
            : v.truncate();

extension RayaFloat64x2Ops on Float64x2 {
  @pragma('raya:simd', 'f64x2.fma')
  Float64x2 fma(Float64x2 b, Float64x2 c) => Float64x2(x * b.x + c.x, y * b.y + c.y);

  @pragma('raya:simd', 'f64x2.sum')
  double sum() => x + y;

  @pragma('raya:simd', 'f64x2.dot')
  double dot(Float64x2 b) => x * b.x + y * b.y;

  @pragma('raya:simd', 'f64x2.floor')
  Float64x2 floor() => Float64x2(x.floorToDouble(), y.floorToDouble());

  @pragma('raya:simd', 'f64x2.ceil')
  Float64x2 ceil() => Float64x2(x.ceilToDouble(), y.ceilToDouble());

  @pragma('raya:simd', 'f64x2.truncate')
  Float64x2 truncate() => Float64x2(x.truncateToDouble(), y.truncateToDouble());

  @pragma('raya:simd', 'f64x2.round')
  Float64x2 round() => Float64x2(x.roundToDouble(), y.roundToDouble());

  @pragma('raya:simd', 'f64x2.equal')
  Int32x4 equal(Float64x2 b) => _mask64(x == b.x, y == b.y);

  @pragma('raya:simd', 'f64x2.notEqual')
  Int32x4 notEqual(Float64x2 b) => _mask64(x != b.x, y != b.y);

  @pragma('raya:simd', 'f64x2.greaterThan')
  Int32x4 greaterThan(Float64x2 b) => _mask64(x > b.x, y > b.y);

  @pragma('raya:simd', 'f64x2.greaterThanOrEqual')
  Int32x4 greaterThanOrEqual(Float64x2 b) => _mask64(x >= b.x, y >= b.y);

  @pragma('raya:simd', 'f64x2.lessThan')
  Int32x4 lessThan(Float64x2 b) => _mask64(x < b.x, y < b.y);

  @pragma('raya:simd', 'f64x2.lessThanOrEqual')
  Int32x4 lessThanOrEqual(Float64x2 b) => _mask64(x <= b.x, y <= b.y);
}

Int32x4 _mask64(bool lo, bool hi) => Int32x4(lo ? -1 : 0, lo ? -1 : 0, hi ? -1 : 0, hi ? -1 : 0);

extension RayaInt32x4Ops on Int32x4 {
  @pragma('raya:simd', 'i32x4.toFloat32x4Value')
  Float32x4 toFloat32x4Value() => Float32x4(x.toDouble(), y.toDouble(), z.toDouble(), w.toDouble());

  @pragma('raya:simd', 'i32x4.mul')
  Int32x4 operator *(Int32x4 b) => Int32x4(x * b.x, y * b.y, z * b.z, w * b.w);

  @pragma('raya:simd', 'i32x4.equal')
  Int32x4 equal(Int32x4 b) => Int32x4(x == b.x ? -1 : 0, y == b.y ? -1 : 0, z == b.z ? -1 : 0, w == b.w ? -1 : 0);

  @pragma('raya:simd', 'i32x4.greaterThan')
  Int32x4 greaterThan(Int32x4 b) => Int32x4(x > b.x ? -1 : 0, y > b.y ? -1 : 0, z > b.z ? -1 : 0, w > b.w ? -1 : 0);

  @pragma('raya:simd', 'i32x4.shl')
  Int32x4 shiftLeft(int n) => Int32x4(x << n, y << n, z << n, w << n);

  @pragma('raya:simd', 'i32x4.sar')
  Int32x4 shiftRightArithmetic(int n) => Int32x4(x >> n, y >> n, z >> n, w >> n);

  @pragma('raya:simd', 'i32x4.shr')
  Int32x4 shiftRightLogical(int n) =>
      Int32x4((x & 0xffffffff) >> n, (y & 0xffffffff) >> n, (z & 0xffffffff) >> n, (w & 0xffffffff) >> n);

  @pragma('raya:simd', 'i32x4.selectF64')
  Float64x2 selectF64(Float64x2 t, Float64x2 f) {
    _scratch
      ..setFloat64(0, t.x, Endian.host)
      ..setFloat64(8, t.y, Endian.host)
      ..setFloat64(16, f.x, Endian.host)
      ..setFloat64(24, f.y, Endian.host);
    final m = [x, y, z, w];
    for (var i = 0; i < 4; i++) {
      final tv = _scratch.getInt32(4 * i, Endian.host), fv = _scratch.getInt32(16 + 4 * i, Endian.host);
      _scratch.setInt32(4 * i, (m[i] & tv) | (~m[i] & fv), Endian.host);
    }
    return Float64x2(_scratch.getFloat64(0, Endian.host), _scratch.getFloat64(8, Endian.host));
  }
}

// A pragma whose signature doesn't match its op is ignored (the body runs).
@pragma('raya:simd', 'f32x4.sum')
double notASum(Float64x2 v) => v.x - v.y;

// ---------------------------------------------------------------------------

final _f32box = Float32List(1);
double f32(double v) => (_f32box..[0] = v)[0];

bool same(double a, double b) => (a.isNaN && b.isNaN) || (a == b && a.isNegative == b.isNegative);

void expectSame(double want, double got, String what) {
  if (!same(want, got)) Expect.fail('$what: want $want, got $got');
}

void expectSame4(List<double> want, Float32x4 got, String what) {
  final g = [got.x, got.y, got.z, got.w];
  for (var i = 0; i < 4; i++) {
    expectSame(f32(want[i]), g[i], '$what lane $i');
  }
}

void expectInts(List<int> want, Int32x4 got, String what) =>
    Expect.listEquals(want.map((v) => v.toSigned(32)).toList(), [got.x, got.y, got.z, got.w], what);

// Hot loops, so JIT optimises them too.
@pragma('vm:never-inline')
void run() {
  final specials = <double>[0.0, -0.0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 0.49999997, 1e-40, -3.4e38, 3.4e38,
      2147483520.0, 2147483648.0, -2147483648.0, -2147483904.0, double.infinity, -double.infinity, double.nan];
  for (var k = 0; k < specials.length; k++) {
    final a = specials[k], b = specials[(k + 3) % specials.length], c = specials[(k + 7) % specials.length];
    final v = Float32x4(a, b, c, -a);
    final l = [f32(a), f32(b), f32(c), f32(-a)];

    // Lanes are floats; pairwise (x+y)+(z+w), each step rounded to float.
    expectSame(f32(f32(l[0] + l[1]) + f32(l[2] + l[3])), v.sum(), 'sum $k');
    final p = [for (var i = 0; i < 4; i++) f32(l[i] * l[(i + 1) % 4])];
    final w = Float32x4(l[1], l[2], l[3], l[0]);
    expectSame(f32(f32(p[0] + p[1]) + f32(p[2] + p[3])), v.dot(w), 'dot $k');

    // NaN and 0.0 vs -0.0 are unspecified for lane min/max, as for
    // Float32x4.min/max (the VM's runtime and compiled code disagree there).
    if (!l.any((x) => x.isNaN || x == 0)) {
      final sorted = [...l]..sort();
      expectSame(sorted.first, v.minLane(), 'minLane $k');
      expectSame(sorted.last, v.maxLane(), 'maxLane $k');
    }

    expectSame4([for (final x in l) x.floorToDouble()], v.floor(), 'floor $k');
    expectSame4([for (final x in l) x.ceilToDouble()], v.ceil(), 'ceil $k');
    expectSame4([for (final x in l) x.truncateToDouble()], v.truncate(), 'truncate $k');
    expectSame4([for (final x in l) x.roundToDouble()], v.round(), 'round $k');
    expectInts([for (final x in l) _sat(x)], v.toInt32x4Truncated(), 'toInt32x4Truncated $k');

    // fma: the exact a*b+c rounded once. a*b of floats is exact in double;
    // pick c so that a*b + c is exact in double too.
    final fa = Float32x4(l[0], 3.0, -0.75, 1e10), fb = Float32x4(1.25, l[1], 8.0, 1e-10);
    final fc = Float32x4(0.5, -2.0, l[2], 3.0);
    final la = [l[0], 3.0, -0.75, f32(1e10)], lb = [1.25, l[1], 8.0, f32(1e-10)], lc = [0.5, -2.0, l[2], 3.0];
    expectSame4([for (var i = 0; i < 4; i++) la[i] * lb[i] + lc[i]], fa.fma(fb, fc), 'fma $k');

    final d = Float64x2(a, b), e = Float64x2(c, a);
    expectSame(a + b, d.sum(), 'sum64 $k');
    expectSame(a * c + b * a, d.dot(e), 'dot64 $k');
    final fd = d.floor(), cd = d.ceil(), td = d.truncate(), rd = d.round();
    expectSame(a.floorToDouble(), fd.x, 'floor64 $k');
    expectSame(b.ceilToDouble(), cd.y, 'ceil64 $k');
    expectSame(a.truncateToDouble(), td.x, 'truncate64 $k');
    expectSame(b.roundToDouble(), rd.y, 'round64 $k');
    int m(bool v) => v ? -1 : 0;
    expectInts([m(a == c), m(a == c), m(b == a), m(b == a)], d.equal(e), 'eq64 $k');
    expectInts([m(a != c), m(a != c), m(b != a), m(b != a)], d.notEqual(e), 'ne64 $k');
    expectInts([m(a > c), m(a > c), m(b > a), m(b > a)], d.greaterThan(e), 'gt64 $k');
    expectInts([m(a >= c), m(a >= c), m(b >= a), m(b >= a)], d.greaterThanOrEqual(e), 'ge64 $k');
    expectInts([m(a < c), m(a < c), m(b < a), m(b < a)], d.lessThan(e), 'lt64 $k');
    expectInts([m(a <= c), m(a <= c), m(b <= a), m(b <= a)], d.lessThanOrEqual(e), 'le64 $k');
    final sel = d.lessThan(e).selectF64(d, e);
    expectSame(a < c ? a : c, sel.x, 'select64 x $k');
    expectSame(b < a ? b : a, sel.y, 'select64 y $k');
  }
  // fma rounds once: (1 + 2^-23) * (1 - 2^-23) - 1 = -2^-46 exactly.
  final one = 1.0 + 1.0 / (1 << 23), other = 1.0 - 1.0 / (1 << 23);
  expectSame4(List.filled(4, -1.0 / (1 << 23) / (1 << 23)),
      Float32x4.splat(one).fma(Float32x4.splat(other), Float32x4.splat(-1.0)), 'fma single rounding');

  final ints = [0, 1, -1, 7, -8, 0x7fffffff, -0x80000000, 0x12345678, -0x12345678, 65536];
  for (var k = 0; k < ints.length; k++) {
    final a = ints[k], b = ints[(k + 1) % ints.length], c = ints[(k + 4) % ints.length], d = ints[(k + 7) % ints.length];
    final x = Int32x4(a, b, c, d), y = Int32x4(b, c, d, a);
    expectInts([a * b, b * c, c * d, d * a], x * y, 'mul $k');
    expectInts([a == b ? -1 : 0, b == c ? -1 : 0, c == d ? -1 : 0, d == a ? -1 : 0], x.equal(y), 'eq $k');
    expectInts([a > b ? -1 : 0, b > c ? -1 : 0, c > d ? -1 : 0, d > a ? -1 : 0], x.greaterThan(y), 'gt $k');
    expectInts([a << 3, b << 3, c << 3, d << 3], x.shiftLeft(3), 'shl $k');
    expectInts([a, b, c, d], x.shiftLeft(0), 'shl0 $k');
    expectInts([a >> 5, b >> 5, c >> 5, d >> 5], x.shiftRightArithmetic(5), 'sar $k');
    expectInts([a >> 31, b >> 31, c >> 31, d >> 31], x.shiftRightArithmetic(31), 'sar31 $k');
    expectInts([(a & 0xffffffff) >> 7, (b & 0xffffffff) >> 7, (c & 0xffffffff) >> 7, (d & 0xffffffff) >> 7],
        x.shiftRightLogical(7), 'shr $k');
    expectSame4([a.toDouble(), b.toDouble(), c.toDouble(), d.toDouble()], x.toFloat32x4Value(), 'i2f $k');
  }
  expectSame(-1.0, notASum(Float64x2(1.0, 2.0)), 'mismatched pragma');
}

void main() {
  for (var i = 0; i < 30; i++) {
    run();
  }
}
