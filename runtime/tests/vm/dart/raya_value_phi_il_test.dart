// Raya (SP-002) guarding test: a loop-carried @pragma('raya:value') instance
// is split into field phis, so the loop allocates nothing.

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

@pragma('raya:value')
final class V3 {
  const V3(this.x, this.y, this.z);
  final double x, y, z;
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
  V3 scale(double s) => V3(x * s, y * s, z * s);
  double dot(V3 o) => x * o.x + y * o.y + z * o.z;
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double integrate(int n) {
  var p = const V3(0, 0, 0);
  const v = V3(1, 2, 3);
  var acc = 0.0;
  for (var i = 0; i < n; i++) {
    p = p + v.scale(0.5);
    acc += p.dot(v);
  }
  return acc + p.x;
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double branches(int n) {
  var p = V3(1, 1, 1);
  for (var i = 0; i < n; i++) {
    if (i.isEven) {
      p = p + const V3(1, 0, 0);
    } else {
      p = p.scale(0.5);
    }
  }
  return p.x + p.y + p.z;
}

// A value class with its own `==` may be re-allocated where it escapes.
@pragma('raya:value')
final class E2 {
  const E2(this.x, this.y);
  final double x, y;
  E2 operator +(E2 o) => E2(x + o.x, y + o.y);
  @override
  bool operator ==(Object o) => o is E2 && o.x == x && o.y == y;
  @override
  int get hashCode => Object.hash(x, y);
}

// The loop-carried value escapes only through the return: one allocation,
// after the loop.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
E2 escapesAfterLoop(int n) {
  var p = const E2(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const E2(1, 2);
  }
  return p;
}

void matchIL$escapesAfterLoop(FlowGraph graph) {
  var allocations = 0;
  for (var block in graph.blocks()) {
    for (var instr in block['is']) {
      if (instr['o'] == 'AllocateObject') allocations++;
    }
  }
  if (allocations != 1) throw 'Expected one AllocateObject, found $allocations';
}

void matchIL$integrate(FlowGraph graph) => _checkNoV3Allocation(graph);
void matchIL$branches(FlowGraph graph) => _checkNoV3Allocation(graph);

void _checkNoV3Allocation(FlowGraph graph) {
  for (var block in graph.blocks()) {
    for (var instr in block['is']) {
      if (instr['o'] == 'AllocateObject') {
        throw 'Found an AllocateObject left in the graph: $instr';
      }
    }
  }
}

void main() {
  // Sum over i of 0.5 * (i + 1) * |v|^2, |v|^2 = 14, plus p.x = 0.5 n.
  Expect.equals(7.0 * 10 * 11 / 2 + 5.0, integrate(10));
  // Reference computed with plain doubles.
  var x = 1.0, y = 1.0, z = 1.0;
  for (var i = 0; i < 7; i++) {
    if (i.isEven) {
      x += 1;
    } else {
      x *= 0.5;
      y *= 0.5;
      z *= 0.5;
    }
  }
  Expect.equals(x + y + z, branches(7));
  Expect.equals(const E2(4, 8), escapesAfterLoop(4));
  Expect.equals(const E2(0, 0), escapesAfterLoop(0));
}
