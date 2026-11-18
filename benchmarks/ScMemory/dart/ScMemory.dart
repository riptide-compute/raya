// Raya (memory lane): allocation-shaped kernels for engine code in AOT.
//
// Each kernel is a hot loop that idiomatic engine Dart writes and that
// allocates on stock 3.13.7 AOT (or would, without Raya). Run with
// tool/raya_bench_memory.sh, which compiles this file AOT with the
// non-product gen_snapshot and runs each kernel in its own process under
// --verbose-gc, so the scavenge count is per kernel.
//
// Usage: RayaMemory <kernel>   prints "<kernel>\t<ns per op>\t<checksum>"
import 'raya:math' as math;
import 'raya:typed_data';

const _runs = 5;

void _bench(String name, int ops, double Function() body) {
  var sum = body(); // warm-up
  var best = double.infinity;
  final sw = Stopwatch();
  for (var r = 0; r < _runs; r++) {
    sw
      ..reset()
      ..start();
    sum = body();
    sw.stop();
    final ns = sw.elapsedMicroseconds * 1000.0;
    if (ns < best) best = ns;
  }
  print('$name\t${(best / ops).toStringAsFixed(3)}\t${sum.toStringAsPrecision(6)}');
}

@pragma('raya:value')
final class V3 {
  final double x, y, z;
  const V3(this.x, this.y, this.z);
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
  V3 operator *(double s) => V3(x * s, y * s, z * s);
  double dot(V3 o) => x * o.x + y * o.y + z * o.z;
  @override
  bool operator ==(Object o) => o is V3 && o.x == x && o.y == y && o.z == z;
  @override
  int get hashCode => Object.hash(x, y, z);
}

// A value class of value classes.
@pragma('raya:value')
final class Ray {
  final V3 o, d;
  const Ray(this.o, this.d);
  Ray step(double t) => Ray(o + d * t, d);
  @override
  bool operator ==(Object other) => other is Ray && other.o == o && other.d == d;
  @override
  int get hashCode => Object.hash(o, d);
}

// A value class without its own == / hashCode (B3: generated field-wise).
@pragma('raya:value')
final class P2 {
  final double x, y;
  const P2(this.x, this.y);
  P2 operator +(P2 o) => P2(x + o.x, y + o.y);
}

const _n = 1 << 22;
final _f64 = Float64List(1 << 16);
final _dbl = List<double>.generate(1 << 16, (i) => i * 0.5);

void _init() {
  for (var i = 0; i < _f64.length; i++) {
    _f64[i] = (i & 255) * 0.25;
    _views[0][i] = (i & 127) * 0.5;
    _views[1][i] = (i & 63) * 1.0;
  }
}

// 1. A loop-carried value (SP-002's case): no allocation.
@pragma('vm:never-inline')
double valueLoop() {
  var p = const V3(0, 0, 0);
  const v = V3(0.5, 0.25, 0.125);
  for (var i = 0; i < _n; i++) {
    p = p + v * 1e-3;
  }
  return p.x + p.y + p.z;
}

// 2. A loop-carried value of values: the field phis of the outer split are
// themselves phis of V3 instances.
@pragma('vm:never-inline')
double valueNested() {
  var r = const Ray(V3(0, 0, 0), V3(0.5, 0.25, 0.125));
  for (var i = 0; i < _n; i++) {
    r = r.step(1e-3);
  }
  return r.o.x + r.o.y + r.o.z;
}

// 3. A value class with no == of its own (B3 generates it).
@pragma('vm:never-inline')
double valueNoEquals() {
  var p = const P2(0, 0);
  const v = P2(0.5, 0.25);
  var hits = 0;
  for (var i = 0; i < _n; i++) {
    p = p + v;
    if ((i & 1023) == 0) hits += _sink(p);
  }
  return p.x + p.y + hits;
}

// Deterministic (Object.hash is seeded per process).
@pragma('vm:never-inline')
int _sink(Object o) => switch (o) {
  V3(:final x) => (x * 64).toInt() & 1,
  P2(:final x) => (x * 64).toInt() & 1,
  _ => 0,
};

// 4. A value that escapes rarely: re-allocated only on the escaping path.
@pragma('vm:never-inline')
double valueEscapeRare() {
  var p = const V3(0, 0, 0);
  const v = V3(0.5, 0.25, 0.125);
  var hits = 0;
  for (var i = 0; i < _n; i++) {
    p = p + v * 1e-3;
    if ((i & 1023) == 0) hits += _sink(p);
  }
  return p.x + p.y + p.z + hits;
}

// 4b. A value passed to and returned from a function too big for the
// default inlining heuristics (Raya inlines small value carriers).
V3 _integrate(V3 p, V3 v, double t) {
  // Normalised interpolation towards v (slerp-shaped: calls into raya:math).
  final dot = p.dot(v);
  final d = dot < -1.0 ? -1.0 : (dot > 1.0 ? 1.0 : dot);
  final th = math.acos(d) * t;
  final s = math.sin(th), c = math.cos(th);
  final r = p * c + (v + p * -d) * s;
  final len = math.sqrt(r.dot(r));
  return len > 0 ? r * (1 / len) : r;
}

@pragma('vm:never-inline')
double valueCall() {
  var p = const V3(1, 0, 0);
  const v = V3(0.0, 0.6, 0.8);
  for (var i = 0; i < _n; i++) {
    p = _integrate(i.isEven ? p : const V3(1, 0, 0), v, 1e-3);
  }
  return p.x + p.y + p.z;
}

// 5. for-in over typed data (an iterator object per loop on stock Dart?).
@pragma('vm:never-inline')
double forInTyped() {
  var s = 0.0;
  final l = _f64;
  for (var k = 0; k < _n ~/ (1 << 16); k++) {
    for (final x in l) {
      s += x;
    }
  }
  return s;
}

// 6. for-in over a List<double>.
@pragma('vm:never-inline')
double forInList() {
  var s = 0.0;
  final l = _dbl;
  for (var k = 0; k < _n ~/ (1 << 16); k++) {
    for (final x in l) {
      s += x;
    }
  }
  return s;
}

// 6b. for-in and forEach over a typed list that arrives as a parameter (not
// an exactly-typed global): on stock Dart a heap iterator and a dynamic `[]`
// returning a boxed double per element.
@pragma('vm:never-inline')
double _sumForIn(Float64List l) {
  var s = 0.0;
  for (final x in l) {
    s += x;
  }
  return s;
}

@pragma('vm:never-inline')
double _sumForEach(Float64List l) {
  var s = 0.0;
  l.forEach((x) {
    s += x;
  });
  return s;
}

final _views = [Float64List(1 << 16), Float64List.sublistView(Float64List(1 << 17), 1 << 16)];

@pragma('vm:never-inline')
double forInParam() {
  var s = 0.0;
  for (var k = 0; k < _n ~/ (1 << 16); k++) {
    s += _sumForIn(_views[k & 1]);
  }
  return s + _sumForIn(_f64);
}

@pragma('vm:never-inline')
double forEachParam() {
  var s = 0.0;
  for (var k = 0; k < _n ~/ (1 << 16); k++) {
    s += _sumForEach(_views[k & 1]);
  }
  return s + _sumForEach(_f64);
}

// 7. forEach with a closure capturing a mutable double: a context, and a
// boxed double per iteration, unless the closure is inlined and its context
// sunk.
@pragma('vm:never-inline')
double forEachClosure() {
  var s = 0.0;
  final l = _f64;
  for (var k = 0; k < _n ~/ (1 << 16); k++) {
    l.forEach((x) {
      s += x;
    });
  }
  return s;
}

// 8. A local closure called in the loop, capturing a mutable accumulator.
@pragma('vm:never-inline')
double localClosure() {
  var s = 0.0;
  void add(double x) => s += x;
  final l = _f64;
  for (var i = 0; i < _n; i++) {
    add(l[i & 0xffff]);
  }
  return s;
}

// 9. A record returned by an inlined helper, carried in the loop.
(double, double) _rot((double, double) p, double c, double s) => (p.$1 * c - p.$2 * s, p.$1 * s + p.$2 * c);

@pragma('vm:never-inline')
double recordLoop() {
  var p = (1.0, 0.0);
  for (var i = 0; i < _n; i++) {
    p = _rot(p, 0.9999998, 0.0006324555);
  }
  return p.$1 + p.$2;
}

// 10. A value read from a Float64List-backed view, accumulated in a value.
@pragma('vm:never-inline')
double valueFromView() {
  final l = _f64;
  var acc = const V3(0, 0, 0);
  for (var i = 0; i < _n; i++) {
    final j = (i * 3) & 0xfff0;
    acc = acc + V3(l[j], l[j + 1], l[j + 2]);
  }
  return acc.x + acc.y + acc.z;
}

final _kernels = <String, (int, double Function())>{
  'value_loop': (_n, valueLoop),
  'value_nested': (_n, valueNested),
  'value_no_equals': (_n, valueNoEquals),
  'value_escape_rare': (_n, valueEscapeRare),
  'value_call': (_n, valueCall),
  'for_in_typed': (_n, forInTyped),
  'for_in_list': (_n, forInList),
  'for_in_param': (_n, forInParam),
  'for_each_param': (_n, forEachParam),
  'for_each_closure': (_n, forEachClosure),
  'local_closure': (_n, localClosure),
  'record_loop': (_n, recordLoop),
  'value_from_view': (_n, valueFromView),
};

void main(List<String> args) {
  _init();
  final only = args.isNotEmpty ? args[0] : 'all';
  for (final MapEntry(:key, :value) in _kernels.entries) {
    if (only == 'all' || only == key) _bench(key, value.$1, value.$2);
  }
}
