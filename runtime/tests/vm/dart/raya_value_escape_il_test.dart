// Raya (SP-002, memory lane) guarding test: values of values split in
// rounds, records split like value classes, and a value allocation whose only
// escapes are on other, non-repeating paths is moved to those escapes. Each
// case checks the IL (where the allocation is) and the result.

import 'dart:math' as math;

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

@pragma('raya:value')
final class V2 {
  const V2(this.x, this.y);
  final double x, y;
  V2 operator +(V2 o) => V2(x + o.x, y + o.y);
  V2 operator *(double s) => V2(x * s, y * s);
}

// A value of values: its field phis merge V2 instances.
@pragma('raya:value')
final class Ray {
  const Ray(this.o, this.d);
  final V2 o, d;
  Ray step(double t) => Ray(o + d * t, d);
}

final List<Object> sink = [];

@pragma('vm:never-inline')
void escape(Object o) => sink.add(o);

// 1. Nested values: no allocation left (needs a second round of splitting).
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double nested(int n) {
  var r = const Ray(V2(0, 0), V2(1, 2));
  for (var i = 0; i < n; i++) {
    r = r.step(0.5);
  }
  return r.o.x + r.o.y;
}

void matchIL$nested(FlowGraph graph) {
  Expect.equals(0, _count(graph, 'AllocateObject'));
}

// 2. Escapes on a cold path: the allocation moves next to the escape.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double escapesRarely(int n) {
  var p = const V2(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const V2(1, 2);
    if ((i & 3) == 0) escape(p);
  }
  return p.x + p.y;
}

void matchIL$escapesRarely(FlowGraph graph) => _allocationsNextToEscape(graph, 1);

// 3. A value class without its own `==`: B3 generates it, so the same holds.
@pragma('raya:value')
final class NoEq {
  const NoEq(this.a, this.b);
  final int a, b;
  NoEq operator +(NoEq o) => NoEq(a + o.a, b + o.b);
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
int noEqEscapesRarely(int n) {
  var p = const NoEq(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const NoEq(1, 2);
    if ((i & 3) == 0) escape(p);
  }
  return p.a + p.b;
}

void matchIL$noEqEscapesRarely(FlowGraph graph) =>
    _allocationsNextToEscape(graph, 1);

// 4. Escapes on both arms of a branch: one allocation per arm, none before.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double escapesOnBothArms(int n) {
  var p = const V2(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const V2(1, 1);
    if ((i & 7) == 0) {
      escape(p);
    } else if ((i & 7) == 1) {
      escape(p);
      escape(p); // Same block: the same re-allocation.
    }
  }
  return p.x;
}

void matchIL$escapesOnBothArms(FlowGraph graph) =>
    _allocationsNextToEscape(graph, 2);

// 5. Not moved: two escapes on one path would allocate twice.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double twoEscapesOnOnePath(int n, bool a, bool b) {
  var p = const V2(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const V2(1, 0);
    if (a) escape(p);
    if (b) escape(p);
  }
  return p.x;
}

void matchIL$twoEscapesOnOnePath(FlowGraph graph) {
  Expect.equals(1, _count(graph, 'AllocateObject'));
  Expect.isFalse(_allocationBlocksCall(graph));
}

// 6. Not moved: the escape is in a loop the allocation isn't in.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double escapesInInnerLoop(int n, int m) {
  var p = const V2(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const V2(1, 0);
    if (i == 3) {
      for (var j = 0; j < m; j++) {
        escape(p);
      }
    }
  }
  return p.x;
}

void matchIL$escapesInInnerLoop(FlowGraph graph) {
  Expect.equals(1, _count(graph, 'AllocateObject'));
  Expect.isFalse(_allocationBlocksCall(graph));
}

// 6b. Not split: the loop-carried phi escapes in an inner loop, where
// re-allocating it would allocate once per inner iteration.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double phiEscapesInInnerLoop(int n, int m) {
  var p = const V2(0, 0);
  for (var i = 0; i < n; i++) {
    for (var j = 0; j < m; j++) {
      escape(p);
    }
    p = p + const V2(1, 0);
  }
  return p.x;
}

void matchIL$phiEscapesInInnerLoop(FlowGraph graph) {
  Expect.equals(1, _count(graph, 'AllocateObject'));
  Expect.isFalse(_allocationBlocksCall(graph));
}

// 6c. A value passed to and returned from a function the default heuristics
// wouldn't inline: it is inlined (--raya-value-inline-carriers), so nothing is
// allocated to cross the call.
V2 _bigStep(V2 p, V2 v, double t) {
  // Normalised interpolation towards v (slerp-shaped: calls into dart:math).
  final dot = p.x * v.x + p.y * v.y;
  final d = dot < -1.0 ? -1.0 : (dot > 1.0 ? 1.0 : dot);
  final th = math.acos(d) * t;
  final s = math.sin(th), c = math.cos(th);
  var x = p.x * c + (v.x - p.x * d) * s;
  var y = p.y * c + (v.y - p.y * d) * s;
  final len = math.sqrt(x * x + y * y);
  if (len > 0) {
    x /= len;
    y /= len;
  }
  return V2(x, y);
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double carrier(int n) {
  var p = const V2(1, 0);
  const v = V2(0.6, 0.8);
  for (var i = 0; i < n; i++) {
    p = _bigStep(p, v, 0.25);
  }
  return p.x + p.y;
}

void matchIL$carrier(FlowGraph graph) {
  Expect.equals(0, _count(graph, 'AllocateObject'));
  Expect.equals(0, _count(graph, 'StaticCall'));
}

// 7. A loop-carried record: no allocation.
(double, double) _rotate((double, double) p, double c, double s) =>
    (p.$1 * c - p.$2 * s, p.$1 * s + p.$2 * c);

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double recordLoop(int n) {
  var p = (1.0, 0.0);
  for (var i = 0; i < n; i++) {
    p = _rotate(p, 0.0, 1.0); // A quarter turn.
  }
  return p.$1 * 10 + p.$2;
}

void matchIL$recordLoop(FlowGraph graph) {
  Expect.equals(0, _count(graph, 'AllocateSmallRecord'));
}

// 8. A loop-carried named record of three fields that escapes rarely.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
int namedRecordEscapes(int n) {
  var r = (a: 0, b: 1, c: 2);
  for (var i = 0; i < n; i++) {
    r = (a: r.b, b: r.c, c: r.a + 1);
    if (i == 5) escape(r);
  }
  return r.a * 100 + r.b * 10 + r.c;
}

void matchIL$namedRecordEscapes(FlowGraph graph) {
  Expect.equals(1, _count(graph, 'AllocateSmallRecord'));
  Expect.isTrue(_allocationBlocksCall(graph, op: 'AllocateSmallRecord'));
}

int _count(FlowGraph graph, String op) {
  var n = 0;
  for (final block in graph.blocks()) {
    for (final instr in block['is']) {
      if (instr['o'] == op) n++;
    }
  }
  return n;
}

// Whether every block that allocates also calls (the escape).
bool _allocationBlocksCall(FlowGraph graph, {String op = 'AllocateObject'}) {
  var any = false;
  for (final block in graph.blocks()) {
    final ops = [for (final instr in block['is']) instr['o']];
    if (!ops.contains(op)) continue;
    any = true;
    if (!ops.contains('StaticCall')) return false;
  }
  return any;
}

void _allocationsNextToEscape(FlowGraph graph, int expected) {
  Expect.equals(expected, _count(graph, 'AllocateObject'));
  Expect.isTrue(_allocationBlocksCall(graph));
}

void main() {
  // r.o after n steps: (0.5 n, n).
  Expect.equals(5.0 + 10.0, nested(10));

  sink.clear();
  Expect.equals(10.0 + 20.0, escapesRarely(10));
  Expect.equals(3, sink.length); // i = 0, 4, 8
  Expect.equals(const V2(1, 2), sink[0]);
  Expect.equals(const V2(9, 18), sink[2]);

  sink.clear();
  Expect.equals(10 + 20, noEqEscapesRarely(10));
  Expect.equals(3, sink.length);
  Expect.equals(const NoEq(5, 10), sink[1]); // generated ==
  Expect.equals(const NoEq(5, 10).hashCode, sink[1].hashCode);

  sink.clear();
  Expect.equals(10.0, escapesOnBothArms(10));
  Expect.equals(6, sink.length); // i = 0 (one), 1 (two), 8 (one), 9 (two)
  Expect.equals(const V2(1, 1), sink[0]);
  Expect.equals(const V2(2, 2), sink[1]);
  Expect.identical(sink[1], sink[2]); // One allocation per block.

  sink.clear();
  // Varied arguments, so type flow analysis can't fold the branches.
  Expect.equals(2.0, twoEscapesOnOnePath(2, false, true));
  Expect.equals(2.0, twoEscapesOnOnePath(2, true, false));
  Expect.equals(4, sink.length);
  sink.clear();
  Expect.equals(4.0, twoEscapesOnOnePath(4, true, true));
  Expect.equals(8, sink.length);
  Expect.identical(sink[0], sink[1]); // One allocation per iteration.

  sink.clear();
  Expect.equals(2.0, escapesInInnerLoop(2, 5));
  Expect.equals(6.0, escapesInInnerLoop(6, 3));
  Expect.equals(3, sink.length);
  Expect.identical(sink[0], sink[2]);
  Expect.equals(const V2(4, 0), sink[0]);

  sink.clear();
  Expect.equals(1.0, phiEscapesInInnerLoop(1, 1));
  Expect.equals(3.0, phiEscapesInInnerLoop(3, 2));
  Expect.equals(7, sink.length);
  Expect.identical(sink[1], sink[2]); // The same p for the whole inner loop.
  Expect.identical(sink[3], sink[4]);
  Expect.equals(const V2(1, 0), sink[3]);

  // The same steps on plain doubles.
  var cp = const V2(1, 0);
  for (var i = 0; i < 5; i++) {
    cp = _bigStepReference(cp);
  }
  Expect.equals(cp.x + cp.y, carrier(5));

  // Four quarter turns are a full one.
  Expect.equals(10.0, recordLoop(4));
  Expect.equals(1.0, recordLoop(1)); // (0, 1)

  sink.clear();
  // (0,1,2) -> (1,2,1) -> (2,1,2) -> (1,2,3) -> (2,3,2) -> (3,2,3) -> (2,3,4)
  Expect.equals(234, namedRecordEscapes(6));
  Expect.equals((a: 2, b: 3, c: 4), sink.single);
}

@pragma('vm:never-inline')
V2 _bigStepReference(V2 p) => _bigStep(p, const V2(0.6, 0.8), 0.25);
