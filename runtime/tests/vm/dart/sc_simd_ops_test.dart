// Splart (SP-008) guarding test: the dart:typed_data SIMD operations whose
// arm64 lowering Splart changed (select -> BSL, scale -> multiply by element,
// Float32x4 <-> Float64x2 -> FCVTL/FCVTN, Float32x4(doubles) -> FCVTN pairs,
// signMask -> CMLT/AND/ADDV, broadcast-shuffle * v -> FMUL by element) give the
// lane-by-lane reference, bit for bit, in JIT and AOT.

import 'dart:typed_data';

import 'package:expect/expect.dart';

final _bits = Uint32List(4);
final _f32 = Float32List.view(_bits.buffer);
final _bits64 = Uint64List(2);
final _f64 = Float64List.view(_bits64.buffer);

double f32(double x) => (_f32..[0] = x)[0];

// NaN sign and payload are unspecified in Dart; compare every NaN as one.
int _canon(int b) => (b & 0x7f800000) == 0x7f800000 && (b & 0x7fffff) != 0 ? 0x7fc00000 : b;

List<int> bitsF(Float32x4 v) {
  _f32[0] = v.x;
  _f32[1] = v.y;
  _f32[2] = v.z;
  _f32[3] = v.w;
  return [for (final b in _bits) _canon(b)];
}

List<int> bitsD(Float64x2 v) {
  _f64[0] = v.x;
  _f64[1] = v.y;
  return [for (var i = 0; i < 2; i++) _f64[i].isNaN ? -1 : _bits64[i]];
}

List<int> bitsOfDoubles(List<double> l) {
  final out = <int>[];
  for (final d in l) {
    _f32[0] = d;
    out.add(_canon(_bits[0]));
  }
  return out;
}

@pragma('vm:never-inline')
Float32x4 select(Int32x4 m, Float32x4 t, Float32x4 f) => m.select(t, f);

@pragma('vm:never-inline')
Float32x4 scale(Float32x4 v, double s) => v.scale(s);

@pragma('vm:never-inline')
Float64x2 scale2(Float64x2 v, double s) => v.scale(s);

@pragma('vm:never-inline')
Float64x2 widen(Float32x4 v) => Float64x2.fromFloat32x4(v);

@pragma('vm:never-inline')
Float32x4 narrow(Float64x2 v) => Float32x4.fromFloat64x2(v);

@pragma('vm:never-inline')
Float32x4 make(double a, double b, double c, double d) => Float32x4(a, b, c, d);

@pragma('vm:never-inline')
int signMaskF(Float32x4 v) => v.signMask;

@pragma('vm:never-inline')
int signMaskI(Int32x4 v) => v.signMask;

@pragma('vm:never-inline')
Float32x4 mulLanes(Float32x4 a, Float32x4 b) =>
    a * b.shuffle(Float32x4.xxxx) +
    a * b.shuffle(Float32x4.yyyy) * a +
    b.shuffle(Float32x4.zzzz) * a -
    b.shuffle(Float32x4.wwww) * b;

void main() {
  final values = <double>[0.0, -0.0, 1.5, -2.75, 1e-40, -3.4e38, double.infinity, double.nan, 1 / 3, 16777217.0];

  // select: bitwise, so check with arbitrary masks.
  final t = Float32x4(1.0, 2.0, 3.0, 4.0), f = Float32x4(-1.0, -2.0, -3.0, -4.0);
  for (final m in [
    Int32x4(-1, 0, -1, 0),
    Int32x4(0x0000ffff, 0xffff0000, 0x80000000, 0x7fffffff),
    Int32x4(0, 0, 0, 0),
  ]) {
    final mb = [m.x, m.y, m.z, m.w].map((x) => x & 0xffffffff).toList();
    final tb = bitsF(t), fb = bitsF(f);
    final want = [for (var i = 0; i < 4; i++) (mb[i] & tb[i]) | (~mb[i] & fb[i] & 0xffffffff)];
    Expect.listEquals(want, bitsF(select(m, t, f)), 'select $mb');
  }

  for (final a in values) {
    for (final s in values) {
      final v = Float32x4(a, -a, 2.0, a);
      // scale: each lane times f32(s), rounded to float.
      final want = [for (final x in [a, -a, 2.0, a]) f32(f32(x) * f32(s))];
      Expect.listEquals(bitsOfDoubles(want), bitsF(scale(v, s)), 'scale $a $s');
      final w = Float64x2(a, s);
      Expect.listEquals(bitsD(Float64x2(a * s, s * s)), bitsD(scale2(w, s)), 'scale2 $a $s');
      // FCVTN: both lanes rounded to float, Z and W zero.
      Expect.listEquals(bitsOfDoubles([f32(a), f32(s), 0.0, 0.0]), bitsF(narrow(w)), 'narrow $a $s');
      Expect.listEquals(bitsOfDoubles([f32(a), f32(s), f32(-a), f32(s)]), bitsF(make(a, s, -a, s)), 'make $a $s');
    }
    final v = Float32x4(a, 1.0, -a, 0.5);
    Expect.listEquals(bitsD(Float64x2(f32(a), 1.0)), bitsD(widen(v)), 'widen $a');
  }

  // signMask: bit 31 of each lane, X in bit 0.
  for (var m = 0; m < 16; m++) {
    final l = [for (var i = 0; i < 4; i++) (m >> i) & 1 == 1 ? -1.5 : 1.5];
    Expect.equals(m, signMaskF(Float32x4(l[0], l[1], l[2], l[3])));
    Expect.equals(m, signMaskI(Int32x4(l[0] < 0 ? -5 : 5, l[1] < 0 ? -5 : 5, l[2] < 0 ? -5 : 5, l[3] < 0 ? -5 : 5)));
  }
  Expect.equals(0xF, signMaskF(Float32x4(-0.0, -double.nan, -double.infinity, -1e-40)));
  Expect.equals(0x5, signMaskI(Int32x4(0x80000000, 0x7fffffff, -1, 0)));

  // Multiply by element.
  for (final x in values) {
    final a = Float32x4(x, 1.25, -3.5, 7.0), b = Float32x4(0.5, x, -1.0, 3.0);
    final la = [f32(x), 1.25, -3.5, 7.0], lb = [0.5, f32(x), -1.0, 3.0];
    final want = [
      for (var i = 0; i < 4; i++)
        f32(f32(f32(f32(la[i] * lb[0]) + f32(f32(la[i] * lb[1]) * la[i])) + f32(lb[2] * la[i])) -
            f32(lb[3] * lb[i])),
    ];
    Expect.listEquals(bitsOfDoubles(want), bitsF(mulLanes(a, b)), 'mulLanes $x');
  }
}
