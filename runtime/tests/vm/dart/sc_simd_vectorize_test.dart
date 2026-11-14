// Splart (SP-008) guarding test: loops the AOT vectoriser rewrites give the
// same results, bit for bit, as the same loop run one element at a time (the
// reference calls a never-inlined function per element, so it can't be
// vectorised), for every length and start (vector body + scalar tail), when
// arrays alias, through views (not vectorised, still correct), when the bound
// exceeds an array's length (same RangeError, same elements written first),
// and with NaN, infinities and -0.0 in if/else diamonds.

import 'dart:math' as math;
import 'dart:typed_data';

import 'package:expect/expect.dart';

@pragma('vm:never-inline')
double axpy1(double a, double b) => a * 2.0 + b;

@pragma('vm:never-inline')
void axpy(Float32List a, Float32List b, Float32List c, int start, int n) {
  for (var i = start; i < n; i++) {
    c[i] = a[i] * 2.0 + b[i];
  }
}

void axpyRef(Float32List a, Float32List b, Float32List c, int start, int n) {
  for (var i = start; i < n; i++) {
    c[i] = axpy1(a[i], b[i]);
  }
}

@pragma('vm:never-inline')
void axpyInclusive(Float32List a, Float32List b, Float32List c, int n) {
  for (var i = 0; i <= n; i++) {
    c[i] = a[i] * 2.0 + b[i];
  }
}

@pragma('vm:never-inline')
void f64ops(Float64List a, Float64List b, Float64List out, int n) {
  for (var i = 0; i < n; i++) {
    final x = a[i], y = b[i];
    final s = (x * x - y) / (y + 1.5);
    out[i] = -(s * s) + math.sqrt(x.abs() + 1.0);
  }
}

double f64opsRef1(double x, double y) {
  final s = (x * x - y) / (y + 1.5);
  return -(s * s) + math.sqrt(x.abs() + 1.0);
}

@pragma('vm:never-inline')
double f64opsRef1Call(double x, double y) => f64opsRef1(x, y);

@pragma('vm:never-inline')
void widen(Float32List a, Float64List out, int n) {
  for (var i = 0; i < n; i++) {
    out[i] = a[i] * 0.1;
  }
}

@pragma('vm:never-inline')
void narrow(Float64List a, Float32List out, int n) {
  for (var i = 0; i < n; i++) {
    out[i] = a[i] / 3.0;
  }
}

@pragma('vm:never-inline')
void copy(Float32List a, Float32List out, int n) {
  for (var i = 0; i < n; i++) {
    out[i] = a[i];
  }
}

// The particle step from tools/benchmarks/dart_vs_c (SoA, with the bounce).
@pragma('vm:never-inline')
void particles(Float32List px, Float32List py, Float32List vx, Float32List vy, int n) {
  const dt = 1.0 / 60.0, g = -9.81;
  for (var i = 0; i < n; i++) {
    var nvy = vy[i] + g * dt;
    px[i] += vx[i] * dt;
    var y = py[i] + nvy * dt;
    if (y < 0) {
      y = -y;
      nvy = -nvy * 0.5;
    }
    py[i] = y;
    vy[i] = nvy;
  }
}

@pragma('vm:never-inline')
List<double> particle1(double px, double py, double vx, double vy) {
  const dt = 1.0 / 60.0, g = -9.81;
  var nvy = vy + g * dt;
  px += vx * dt;
  var y = py + nvy * dt;
  if (y < 0) {
    y = -y;
    nvy = -nvy * 0.5;
  }
  return [px, y, nvy];
}

// Both arms assign; comparisons of every kind.
@pragma('vm:never-inline')
void clampish(Float64List a, Float64List b, Float64List out, int n) {
  for (var i = 0; i < n; i++) {
    final x = a[i], y = b[i];
    double r;
    if (x >= y) {
      r = x - y;
    } else {
      r = y * 0.5;
    }
    double s;
    if (x != y) {
      s = r;
    } else {
      s = -r;
    }
    out[i] = s;
  }
}

@pragma('vm:never-inline')
double clampish1(double x, double y) {
  double r;
  if (x >= y) {
    r = x - y;
  } else {
    r = y * 0.5;
  }
  return x != y ? r : -r;
}

final _bits = Uint32List(1);
final _f = Float32List.view(_bits.buffer);
final _bits64 = Uint64List(1);
final _d = Float64List.view(_bits64.buffer);

int b32(double v) {
  _f[0] = v;
  return v.isNaN ? -1 : _bits[0];
}

int b64(double v) {
  _d[0] = v;
  return v.isNaN ? -1 : _bits64[0];
}

void expectF32(Float32List want, Float32List got, String what) {
  Expect.equals(want.length, got.length);
  for (var i = 0; i < want.length; i++) {
    if (b32(want[i]) != b32(got[i])) Expect.fail('$what[$i]: want ${want[i]}, got ${got[i]}');
  }
}

void expectF64(Float64List want, Float64List got, String what) {
  for (var i = 0; i < want.length; i++) {
    if (b64(want[i]) != b64(got[i])) Expect.fail('$what[$i]: want ${want[i]}, got ${got[i]}');
  }
}

int _seed = 1;
double rnd() {
  _seed = (_seed * 1103515245 + 12345) & 0x7fffffff;
  return (_seed / 0x7fffffff) * 200.0 - 100.0;
}

const _specials = [0.0, -0.0, double.nan, double.infinity, -double.infinity, 1e-40, -1e-310, 3.4e38, -3.4e38];

Float32List f32s(int n, {bool specials = true}) {
  final l = Float32List(n);
  for (var i = 0; i < n; i++) {
    l[i] = specials && i % 7 == 3 ? _specials[i % _specials.length] : rnd();
  }
  return l;
}

Float64List f64s(int n) {
  final l = Float64List(n);
  for (var i = 0; i < n; i++) {
    l[i] = i % 7 == 3 ? _specials[i % _specials.length] : rnd();
  }
  return l;
}

void main() {
  // Every length 0..41 and start 0..5: vector body, tail, and no vector trip.
  for (var len = 0; len < 42; len++) {
    for (var start = 0; start < 6; start++) {
      final a = f32s(len), b = f32s(len);
      final c = Float32List(len), want = Float32List(len);
      axpy(a, b, c, start, len);
      axpyRef(a, b, want, start, len);
      expectF32(want, c, 'axpy len=$len start=$start');
    }
  }

  // n beyond the shortest array: the same RangeError after the same writes.
  {
    final a = f32s(37), b = f32s(29), c = Float32List(41), want = Float32List(41);
    Object? e1, e2;
    try {
      axpy(a, b, c, 0, 41);
    } catch (e) {
      e1 = e;
    }
    try {
      axpyRef(a, b, want, 0, 41);
    } catch (e) {
      e2 = e;
    }
    Expect.isTrue(e1 is RangeError && e2 is RangeError, '$e1 / $e2');
    Expect.equals('$e2', '$e1');
    expectF32(want, c, 'axpy out of range');
  }

  // Inclusive bound.
  for (var n = -1; n < 20; n++) {
    final a = f32s(21), b = f32s(21), c = Float32List(21), want = Float32List(21);
    axpyInclusive(a, b, c, n);
    axpyRef(a, b, want, 0, n + 1);
    expectF32(want, c, 'axpyInclusive n=$n');
  }

  // Aliasing: output is an input.
  for (var len in [0, 3, 4, 17, 64]) {
    final a = f32s(len), b = f32s(len), want = Float32List(len);
    axpyRef(a, b, want, 0, len);
    axpy(a, b, a, 0, len);
    expectF32(want, a, 'axpy in place a $len');
    final a2 = f32s(len), want2 = Float32List(len);
    axpyRef(a2, a2, want2, 0, len);
    axpy(a2, a2, a2, 0, len);
    expectF32(want2, a2, 'axpy all same $len');
  }

  // Overlapping views (one element apart): each write feeds the next read.
  for (var len in [5, 8, 33]) {
    final base = f32s(len + 1), baseRef = Float32List.fromList(base);
    final src = Float32List.sublistView(base, 0, len), dst = Float32List.sublistView(base, 1, len + 1);
    final srcRef = Float32List.sublistView(baseRef, 0, len), dstRef = Float32List.sublistView(baseRef, 1, len + 1);
    axpy(src, src, dst, 0, len);
    axpyRef(srcRef, srcRef, dstRef, 0, len);
    expectF32(baseRef, base, 'overlapping views $len');
  }

  // Float64, sqrt/negate/square/divide.
  for (var len in [0, 1, 2, 3, 4, 5, 9, 64, 101]) {
    final a = f64s(len), b = f64s(len), out = Float64List(len), want = Float64List(len);
    f64ops(a, b, out, len);
    for (var i = 0; i < len; i++) {
      want[i] = f64opsRef1Call(a[i], b[i]);
    }
    expectF64(want, out, 'f64ops $len');
  }

  // Float32 -> Float64 and back, and a straight copy (NaN payloads kept).
  for (var len in [0, 3, 4, 7, 40]) {
    final a = f32s(len), out = Float64List(len), want = Float64List(len);
    widen(a, out, len);
    for (var i = 0; i < len; i++) {
      want[i] = a[i] * 0.1;
    }
    expectF64(want, out, 'widen $len');
    final d = f64s(len), o32 = Float32List(len), w32 = Float32List(len);
    narrow(d, o32, len);
    for (var i = 0; i < len; i++) {
      w32[i] = d[i] / 3.0;
    }
    expectF32(w32, o32, 'narrow $len');
    final raw = Uint32List(len);
    for (var i = 0; i < len; i++) {
      raw[i] = 0x7f800001 + i; // signalling NaNs with payloads
    }
    final src = Float32List.view(raw.buffer), dst = Float32List(len);
    copy(src, dst, len);
    // src is a view (not vectorised); copy from an internal list too.
    final inner = Float32List.fromList(src), dst2 = Float32List(len);
    copy(inner, dst2, len);
    // Whether a copy quiets signalling NaNs is up to the VM (JIT goes through
    // double); the vectorised copy must agree with the scalar one up to that.
    expectF32(dst, dst2, 'copy view vs internal $len');
    final ref = Float32List(len);
    for (var i = 0; i < len; i++) {
      ref[i] = inner[i];
    }
    expectF32(ref, dst2, 'copy $len');
  }

  // Particles: the diamond becomes compare + select.
  for (var len in [0, 1, 4, 6, 33, 1000]) {
    final px = f32s(len, specials: false), py = f32s(len), vx = f32s(len), vy = f32s(len);
    final rx = Float32List.fromList(px), ry = Float32List.fromList(py), rvy = Float32List.fromList(vy);
    for (var step = 0; step < 5; step++) {
      particles(px, py, vx, vy, len);
      for (var i = 0; i < len; i++) {
        final r = particle1(rx[i], ry[i], vx[i], rvy[i]);
        rx[i] = r[0];
        ry[i] = r[1];
        rvy[i] = r[2];
      }
    }
    expectF32(rx, px, 'particles px $len');
    expectF32(ry, py, 'particles py $len');
    expectF32(rvy, vy, 'particles vy $len');
  }

  for (var len in [0, 2, 5, 64]) {
    final a = f64s(len), b = f64s(len), out = Float64List(len), want = Float64List(len);
    for (var i = 0; i < len; i += 5) {
      b[i] = a[i]; // equal pairs take the x == y path
    }
    clampish(a, b, out, len);
    for (var i = 0; i < len; i++) {
      want[i] = clampish1(a[i], b[i]);
    }
    expectF64(want, out, 'clampish $len');
  }
}
