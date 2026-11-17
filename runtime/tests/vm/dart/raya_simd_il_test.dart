// Raya (SP-008) guarding test: the arm64 AOT graph has
//  - a vector loop (Float64x2 arithmetic, FCVTL/FCVTN conversions) in front of
//    an element-wise Float32List loop, and compare + select for its if;
//  - no vector loop when an array is a view (aliasing can't be proven);
//  - one multiply-by-element per `v * c.shuffle(<broadcast>)`;
//  - one SimdOp per @pragma('raya:simd') intrinsic call;
//  - no allocation for a loop-carried Float32x8 (@pragma('raya:value') pair).
// On other targets the graphs are upstream's, so only arm64 is checked.

import 'raya:ffi';
import 'raya:typed_data';

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void axpy(Float32List a, Float32List b, Float32List c, int n) {
  for (var i = 0; i < n; i++) {
    c[i] = a[i] * 2.0 + b[i];
  }
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void bounce(Float32List py, Float32List vy, int n) {
  for (var i = 0; i < n; i++) {
    var y = py[i] + vy[i];
    if (y < 0) y = -y;
    py[i] = y;
  }
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void viaView(Float32List a, Float32List c, int n) {
  for (var i = 0; i < n; i++) {
    c[i] = a[i] + 1.0;
  }
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
Float32x4 mat4col(Float32x4 v0, Float32x4 v1, Float32x4 v2, Float32x4 v3, Float32x4 c) =>
    v0 * c.shuffle(Float32x4.xxxx) +
    v1 * c.shuffle(Float32x4.yyyy) +
    v2 * c.shuffle(Float32x4.zzzz) +
    v3 * c.shuffle(Float32x4.wwww);

extension on Float32x4 {
  @pragma('raya:simd', 'f32x4.fma')
  Float32x4 fma(Float32x4 b, Float32x4 c) => Float32x4(x * b.x + c.x, y * b.y + c.y, z * b.z + c.z, w * b.w + c.w);

  @pragma('raya:simd', 'f32x4.dot')
  double dot(Float32x4 b) {
    final p = this * b, s = p + p.shuffle(Float32x4.yxwz);
    return (s + s.shuffle(Float32x4.zwxy)).x;
  }
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double intrinsics(Float32x4 a, Float32x4 b, Float32x4 c) => a.fma(b, c).dot(a);

@pragma('raya:value')
final class F8 {
  const F8(this.lo, this.hi);
  final Float32x4 lo, hi;
  F8 operator +(F8 o) => F8(lo + o.lo, hi + o.hi);
  @override
  bool operator ==(Object o) => o is F8 && o.lo.equal(lo).signMask == 15 && o.hi.equal(hi).signMask == 15;
  @override
  int get hashCode => 0;
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double accumulate(Float32x4List l) {
  var acc = F8(Float32x4.zero(), Float32x4.zero());
  for (var i = 0; i + 1 < l.length; i += 2) {
    acc = acc + F8(l[i], l[i + 1]);
  }
  return acc.lo.x + acc.hi.w;
}

bool get _arm64 => Abi.current() == Abi.macosArm64 || Abi.current() == Abi.iosArm64 ||
    Abi.current() == Abi.androidArm64 || Abi.current() == Abi.linuxArm64 || Abi.current() == Abi.fuchsiaArm64;

Map<String, int> _ops(FlowGraph graph) {
  final ops = <String, int>{};
  for (final block in graph.blocks()) {
    for (final instr in [...?block['d'], ...?block['is']]) {
      final o = instr['o'] as String;
      final name = o == 'SimdOp' ? 'SimdOp:${(instr['d'] as List)[0]}' : o;
      ops[name] = (ops[name] ?? 0) + 1;
    }
  }
  return ops;
}

void _expectOps(FlowGraph graph, Map<String, int> atLeast, {List<String> none = const []}) {
  if (!_arm64) return;
  final ops = _ops(graph);
  atLeast.forEach((op, n) {
    if ((ops[op] ?? 0) < n) throw 'Expected at least $n $op, got ${ops[op] ?? 0}: $ops';
  });
  for (final op in none) {
    if (ops.containsKey(op)) throw 'Expected no $op: $ops';
  }
}

void matchIL$axpy(FlowGraph graph) => _expectOps(graph, {
      'SimdOp:Float32x4ToFloat64x2': 2,
      'SimdOp:RayaFloat32x4HighToFloat64x2': 2,
      'SimdOp:Float64x2Mul': 2,
      'SimdOp:Float64x2Add': 2,
      'SimdOp:RayaFloat64x2PairToFloat32x4': 1,
    });

void matchIL$bounce(FlowGraph graph) => _expectOps(graph, {
      'SimdOp:RayaFloat64x2LessThan': 2,
      'SimdOp:RayaFloat64x2Select': 2,
      'SimdOp:Float64x2Negate': 2,
    });

void matchIL$viaView(FlowGraph graph) => _expectOps(graph, {}, none: ['SimdOp:RayaFloat64x2PairToFloat32x4']);

void matchIL$mat4col(FlowGraph graph) =>
    _expectOps(graph, {'SimdOp:RayaFloat32x4MulLane': 4}, none: ['SimdOp:Float32x4Shuffle', 'SimdOp:Float32x4Mul']);

void matchIL$intrinsics(FlowGraph graph) =>
    _expectOps(graph, {'SimdOp:RayaFloat32x4Fma': 1, 'SimdOp:RayaFloat32x4Dot': 1}, none: ['StaticCall']);

void matchIL$accumulate(FlowGraph graph) => _expectOps(graph, {}, none: ['AllocateObject']);

void main() {
  final a = Float32List.fromList([1, 2, 3, 4, 5, 6, 7]), b = Float32List.fromList([1, 1, 1, 1, 1, 1, 1]);
  final c = Float32List(7);
  axpy(a, b, c, 7);
  Expect.listEquals([3.0, 5.0, 7.0, 9.0, 11.0, 13.0, 15.0], c);
  final py = Float32List.fromList([1, -5, 2, -1, 0.5]), vy = Float32List.fromList([-2, 1, 1, -1, 0]);
  bounce(py, vy, 5);
  Expect.listEquals([1.0, 4.0, 3.0, 2.0, 0.5], py);
  final base = Float32List.fromList([1, 2, 3, 4, 5, 6]);
  viaView(Float32List.sublistView(base, 0, 5), Float32List.sublistView(base, 1), 5);
  Expect.listEquals([1.0, 2.0, 3.0, 4.0, 5.0, 6.0], base);
  final r = mat4col(Float32x4(1, 0, 0, 0), Float32x4(0, 1, 0, 0), Float32x4(0, 0, 1, 0), Float32x4(0, 0, 0, 1),
      Float32x4(5, 6, 7, 8));
  Expect.listEquals([5.0, 6.0, 7.0, 8.0], [r.x, r.y, r.z, r.w]);
  Expect.equals(1.0 * (1 * 2 + 1) + 2.0 * (2 * 2 + 1) + 3.0 * (3 * 2 + 1) + 4.0 * (4 * 2 + 1),
      intrinsics(Float32x4(1, 2, 3, 4), Float32x4.splat(2), Float32x4.splat(1)));
  final l = Float32x4List(4);
  for (var i = 0; i < 4; i++) {
    l[i] = Float32x4.splat(i.toDouble());
  }
  Expect.equals(0.0 + 2.0 + 1.0 + 3.0, accumulate(l));
}
