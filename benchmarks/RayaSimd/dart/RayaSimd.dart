// Raya (SP-008) benchmark: SIMD kernels the monorepo's dart_vs_c suite
// doesn't cover (dot products, colour conversion, an element-wise loop), the
// twin of ../c/raya_simd.c. tool/raya_bench_simd.sh compiles it AOT with a
// stock and a Raya SDK and runs it next to the C binaries.
// Variants: scalar (typed data, one element at a time; the vectoriser's
// input), simd (dart:typed_data Float32x4), rayasimd (the package:raya_simd
// intrinsics, declared here with the same pragmas and bodies).
// Output: "<kernel>/<variant>\t<ns per element>\t<checksum>", best of 7 runs.
import 'dart:typed_data';

const _n = 1 << 20;
final _a = Float32List(_n * 4), _b = Float32List(_n * 4), _out = Float32List(_n * 4);
final _r = Float32List(_n), _g = Float32List(_n), _bl = Float32List(_n), _y = Float32List(_n);
final _xs = Float32List(_n), _ys = Float32List(_n);
final _rgba = Uint32List(_n);

int _s32 = 1;
double _rnd() {
  _s32 = (_s32 * 1664525 + 1013904223) & 0xffffffff;
  return (_s32 >> 8) * (1.0 / 16777216.0);
}

void _bench(String name, int n, double Function() k) {
  var sum = k(), best = double.infinity;
  final sw = Stopwatch();
  for (var i = 0; i < 7; i++) {
    sw
      ..reset()
      ..start();
    sum = k();
    sw.stop();
    final t = sw.elapsedMicroseconds * 1000.0;
    if (t < best) best = t;
  }
  print('$name\t${(best / n).toStringAsFixed(3)}\t${sum.toStringAsPrecision(6)}');
}

extension on Float32x4 {
  @pragma('raya:simd', 'f32x4.fma')
  Float32x4 fma(Float32x4 b, Float32x4 c) => Float32x4(x * b.x + c.x, y * b.y + c.y, z * b.z + c.z, w * b.w + c.w);

  @pragma('raya:simd', 'f32x4.sum')
  double sum() {
    final s = this + shuffle(Float32x4.yxwz);
    return (s + s.shuffle(Float32x4.zwxy)).x;
  }

  @pragma('raya:simd', 'f32x4.dot')
  double dot(Float32x4 b) => (this * b).sum();

  @pragma('raya:simd', 'f32x4.round')
  Float32x4 round() => Float32x4(x.roundToDouble(), y.roundToDouble(), z.roundToDouble(), w.roundToDouble());

  @pragma('raya:simd', 'f32x4.toInt32x4Truncated')
  Int32x4 toInt32x4Truncated() => Int32x4(x.toInt(), y.toInt(), z.toInt(), w.toInt());
}

extension on Int32x4 {
  @pragma('raya:simd', 'i32x4.shl')
  Int32x4 shiftLeft(int n) => Int32x4(x << n, y << n, z << n, w << n);
}

double _sampleOut() {
  var s = 0.0;
  for (var i = 0; i < _n; i += 1021) {
    s += _out[i];
  }
  return s;
}

// 1. dot4: out[i] = dot(a[i], b[i]).
@pragma('vm:never-inline')
double dot4Scalar() {
  final a = _a, b = _b, out = _out;
  for (var i = 0; i < _n; i++) {
    final j = 4 * i;
    out[i] = (a[j] * b[j] + a[j + 1] * b[j + 1]) + (a[j + 2] * b[j + 2] + a[j + 3] * b[j + 3]);
  }
  return _sampleOut();
}

@pragma('vm:never-inline')
double dot4Simd() {
  final a = Float32x4List.view(_a.buffer), b = Float32x4List.view(_b.buffer), out = _out;
  for (var i = 0; i < _n; i++) {
    final p = a[i] * b[i], s = p + p.shuffle(Float32x4.yxwz);
    out[i] = (s + s.shuffle(Float32x4.zwxy)).x;
  }
  return _sampleOut();
}

@pragma('vm:never-inline')
double dot4RayaSimd() {
  final a = Float32x4List.view(_a.buffer), b = Float32x4List.view(_b.buffer), out = _out;
  for (var i = 0; i < _n; i++) {
    out[i] = a[i].dot(b[i]);
  }
  return _sampleOut();
}

// 2. dot: one long dot product.
@pragma('vm:never-inline')
double dotScalar() {
  final a = _a, b = _b;
  var acc = 0.0;
  for (var i = 0; i < _n * 4; i++) {
    acc += a[i] * b[i];
  }
  return acc;
}

@pragma('vm:never-inline')
double dotSimd() {
  final a = Float32x4List.view(_a.buffer), b = Float32x4List.view(_b.buffer);
  var acc = Float32x4.zero();
  for (var i = 0; i < _n; i++) {
    acc += a[i] * b[i];
  }
  final s = acc + acc.shuffle(Float32x4.yxwz);
  return (s + s.shuffle(Float32x4.zwxy)).x;
}

@pragma('vm:never-inline')
double dotRayaSimd() {
  final a = Float32x4List.view(_a.buffer), b = Float32x4List.view(_b.buffer);
  var acc = Float32x4.zero();
  for (var i = 0; i < _n; i++) {
    acc = a[i].fma(b[i], acc);
  }
  return acc.sum();
}

// 3. luma (SoA, element-wise).
@pragma('vm:never-inline')
double lumaScalar() {
  final r = _r, g = _g, b = _bl, y = _y;
  for (var i = 0; i < _n; i++) {
    y[i] = 0.2126 * r[i] + 0.7152 * g[i] + 0.0722 * b[i];
  }
  var s = 0.0;
  for (var i = 0; i < _n; i += 1021) {
    s += y[i];
  }
  return s;
}

double _sampleRgba() {
  var s = 0.0;
  for (var i = 0; i < _n; i += 1021) {
    s += _rgba[i];
  }
  return s;
}

// 4. pack: float RGBA in [0, 1] -> RGBA8.
@pragma('vm:never-inline')
double packScalar() {
  final a = _a, out = _rgba;
  for (var i = 0; i < _n; i++) {
    var px = 0;
    for (var c = 0; c < 4; c++) {
      var v = a[4 * i + c] * 1.25 - 0.1;
      v = v < 0 ? 0.0 : (v > 1 ? 1.0 : v);
      px |= (v * 255.0).round() << (8 * c);
    }
    out[i] = px;
  }
  return _sampleRgba();
}

@pragma('vm:never-inline')
double packSimd() {
  final a = Float32x4List.view(_a.buffer), out = _rgba;
  final k = Float32x4.splat(1.25), o = Float32x4.splat(0.1), lo = Float32x4.zero(), hi = Float32x4.splat(255.0);
  for (var i = 0; i < _n; i++) {
    final v = ((a[i] * k - o) * hi).clamp(lo, hi);
    out[i] = v.x.round() | (v.y.round() << 8) | (v.z.round() << 16) | (v.w.round() << 24);
  }
  return _sampleRgba();
}

@pragma('vm:never-inline')
double packRayaSimd() {
  final a = Float32x4List.view(_a.buffer), out = _rgba;
  final k = Float32x4.splat(1.25), o = Float32x4.splat(0.1), lo = Float32x4.zero(), hi = Float32x4.splat(255.0);
  for (var i = 0; i < _n; i++) {
    final q = ((a[i] * k - o) * hi).clamp(lo, hi).round().toInt32x4Truncated();
    // Lanes 0-255, so the byte shifts don't overlap: OR == add.
    final s = q | q.shiftLeft(8).shuffle(Int32x4.yzwx) | q.shiftLeft(16).shuffle(Int32x4.zwxy) |
        q.shiftLeft(24).shuffle(Int32x4.wxyz);
    out[i] = s.x;
  }
  return _sampleRgba();
}

// 5. axpy (element-wise; Raya vectorises the scalar loop).
@pragma('vm:never-inline')
double axpyScalar() {
  final xs = _xs, ys = _ys;
  for (var i = 0; i < _n; i++) {
    ys[i] = xs[i] * 2.0 + ys[i] * 0.5;
  }
  var s = 0.0;
  for (var i = 0; i < _n; i += 1021) {
    s += ys[i];
  }
  return s;
}

void main(List<String> args) {
  for (var i = 0; i < _n * 4; i++) {
    _a[i] = _rnd();
    _b[i] = _rnd();
  }
  for (var i = 0; i < _n; i++) {
    _r[i] = _rnd();
    _g[i] = _rnd();
    _bl[i] = _rnd();
    _xs[i] = _rnd();
    _ys[i] = _rnd();
  }
  _bench('dot4/scalar', _n, dot4Scalar);
  _bench('dot4/simd', _n, dot4Simd);
  _bench('dot4/rayasimd', _n, dot4RayaSimd);
  _bench('dot/scalar', _n * 4, dotScalar);
  _bench('dot/simd', _n * 4, dotSimd);
  _bench('dot/rayasimd', _n * 4, dotRayaSimd);
  _bench('luma/scalar', _n, lumaScalar);
  _bench('pack/scalar', _n, packScalar);
  _bench('pack/simd', _n, packSimd);
  _bench('pack/rayasimd', _n, packRayaSimd);
  _bench('axpy/scalar', _n, axpyScalar);
}
