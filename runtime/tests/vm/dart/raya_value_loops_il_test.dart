// Raya (memory lane) guarding test: engine-style loops over typed data
// allocate nothing in AOT: for-in (lowered to an indexed loop by the front
// end: no iterator object, no boxed element), forEach with a closure literal
// (lowered too, so the closure is inlined: no closure, context or boxed
// double left), a local function capturing a mutable double, and a value
// built from Float64List elements. main() checks the lowering keeps
// semantics (break, continue, captured loop variables, int and SIMD lists,
// tear-offs), in JIT and AOT. Measured by
// benchmarks/RayaMemory (tool/raya_bench_memory.sh); this pins the IL.

import 'dart:typed_data';

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

@pragma('raya:value')
final class V3 {
  const V3(this.x, this.y, this.z);
  final double x, y, z;
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double forIn(Float64List l) {
  var s = 0.0;
  for (final x in l) {
    s += x;
  }
  return s;
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double forEachClosure(Float64List l) {
  var s = 0.0;
  l.forEach((x) {
    s += x;
  });
  return s;
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double localFunction(Float64List l) {
  var s = 0.0;
  void add(double x) => s += x;
  for (var i = 0; i < l.length; i++) {
    add(l[i]);
  }
  return s;
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double valueFromView(Float64List l) {
  var acc = const V3(0, 0, 0);
  for (var i = 0; i + 2 < l.length; i += 3) {
    acc = acc + V3(l[i], l[i + 1], l[i + 2]);
  }
  return acc.x + acc.y * 10 + acc.z * 100;
}

const _allocations = {
  'AllocateObject',
  'AllocateClosure',
  'AllocateContext',
  'AllocateUninitializedContext',
  'AllocateSmallRecord',
  'AllocateRecord',
  'Box',
  'BoxInt64',
};

void _noAllocationInLoops(FlowGraph graph) {
  // Every allocation or box must be outside loops: blocks that are not in a
  // loop are B0/B1 and the exit; simplest is to forbid them in any block
  // that a back edge reaches, so check every block but the return block.
  for (final block in graph.blocks()) {
    final ops = [for (final instr in block['is']) instr['o'] as String];
    if (ops.contains('DartReturn')) continue;
    for (final op in ops) {
      Expect.isFalse(_allocations.contains(op), '$op in B${block['b']}');
    }
  }
}

void matchIL$forIn(FlowGraph graph) => _noAllocationInLoops(graph);
void matchIL$forEachClosure(FlowGraph graph) => _noAllocationInLoops(graph);
void matchIL$localFunction(FlowGraph graph) => _noAllocationInLoops(graph);
void matchIL$valueFromView(FlowGraph graph) => _noAllocationInLoops(graph);

@pragma('vm:never-inline')
List<int Function()> captures(Int32List l) {
  final result = <int Function()>[];
  for (final x in l) {
    if (x == 2) continue;
    if (x == 5) break;
    result.add(() => x); // A fresh x per iteration.
  }
  return result;
}

int _total = 0;
void _addToTotal(int x) => _total += x;

@pragma('vm:never-inline')
Float32x4 simdSum(Float32x4List l) {
  var acc = Float32x4.zero();
  for (final v in l) {
    acc += v;
  }
  l.forEach((v) {
    acc += v;
  });
  return acc;
}

@pragma('vm:never-inline')
int nestedUint8(Uint8List a, Uint8List b) {
  var s = 0;
  for (var x in a) {
    x *= 2; // A non-final loop variable.
    for (final y in b) {
      s += x * y;
    }
  }
  return s;
}

void main() {
  final c = captures(Int32List.fromList([1, 2, 3, 4, 5, 6]));
  Expect.listEquals([1, 3, 4], [for (final f in c) f()]);

  _total = 0;
  Int32List.fromList([1, 2, 3]).forEach(_addToTotal); // A tear-off.
  Expect.equals(6, _total);

  final simd = simdSum(Float32x4List.fromList(
      [Float32x4(1, 2, 3, 4), Float32x4(10, 20, 30, 40)]));
  Expect.equals(22.0, simd.x);
  Expect.equals(88.0, simd.w);

  Expect.equals(2 * (1 + 2) * (3 + 4),
      nestedUint8(Uint8List.fromList([1, 2]), Uint8List.fromList([3, 4])));

  // Views and unmodifiable views are typed lists too.
  final view = Float64List.sublistView(Float64List.fromList([9, 1, 2, 3]), 1);
  Expect.equals(6.0, forIn(view));
  Expect.equals(6.0, forEachClosure(view));
  Expect.equals(6.0, forIn(view.asUnmodifiableView()));

  final l = Float64List.fromList([1, 2, 3, 4, 5, 6]);
  Expect.equals(21.0, forIn(l));
  Expect.equals(21.0, forEachClosure(l));
  Expect.equals(21.0, localFunction(l));
  Expect.equals(5.0 + 70.0 + 900.0, valueFromView(l));
  final empty = Float64List(0);
  Expect.equals(0.0, forIn(empty));
  Expect.equals(0.0, forEachClosure(empty));
  Expect.equals(0.0, localFunction(empty));
  Expect.equals(0.0, valueFromView(empty));
}
