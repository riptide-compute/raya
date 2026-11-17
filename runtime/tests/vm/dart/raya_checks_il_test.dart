// Raya (SP-006) guarding test: AOT bounds-check elimination by loop
// versioning and check combining.
//
// For each kernel the optimized graph must contain a loop (a strongly
// connected set of blocks) that accesses typed data without a single
// GenericCheckBound: the fast version. Versioned kernels also keep the
// original, checked loop for when the guard fails. raya_checks_semantics_test
// proves the observable behaviour is unchanged.

import 'raya:typed_data';

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

import 'raya_struct_list_lib.dart';

// SoA particles: four lists, one loop bound, nested in a steps loop.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void particles(Float32List px, Float32List py, Float32List vx, Float32List vy,
    int steps, int n) {
  for (var s = 0; s < steps; s++) {
    for (var i = 0; i < n; i++) {
      px[i] += vx[i] * 0.5;
      py[i] += vy[i] * 0.5;
    }
  }
}

// AoS with a stride (the index is i << 3 after canonicalization).
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void aos(Float32List a, int n) {
  for (var i = 0; i < n; i++) {
    final b = i * 8;
    a[b] += a[b + 4];
    a[b + 1] += a[b + 5];
  }
}

// 4x4 matrix rows: an inner loop with a constant trip count.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void mat(Float32List v, Float32List m, Float32List o, int count) {
  for (var i = 0; i < count; i++) {
    final b = i * 16;
    for (var r = 0; r < 4; r++) {
      o[b + r] = v[r] * m[b] + v[4 + r] * m[b + 1] + v[8 + r] * m[b + 2] +
          v[12 + r] * m[b + 3];
    }
  }
}

// Bounds from a constant: the loop runs to a constant, the lists are params.
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double constantBound(Float64List a, Float64List b) {
  var s = 0.0;
  for (var i = 0; i < 64; i++) {
    s += a[i] * b[i];
  }
  return s;
}

// Data-dependent indices: check combining (one guard per base).
@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
double gather(Float32List bones, Uint8List idx, int n) {
  var s = 0.0;
  for (var i = 0; i < n; i++) {
    final m = idx[i] * 4;
    s += bones[m] + bones[m + 1] * 2 + bones[m + 2] * 3 + bones[m + 3] * 4;
  }
  return s;
}

// StructList (SP-005) elements: one index check per access, on two lists
// with a separate bound.
@pragma('raya:value')
final class V3 {
  const V3(this.x, this.y, this.z);
  @pragma('raya:f32')
  final double x;
  @pragma('raya:f32')
  final double y;
  @pragma('raya:f32')
  final double z;
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
  V3 operator *(double s) => V3(x * s, y * s, z * s);
  @override
  bool operator ==(Object o) => o is V3 && o.x == x && o.y == y && o.z == z;
  @override
  int get hashCode => Object.hash(x, y, z);
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void structStep(StructList<V3> pos, StructList<V3> vel, int n, double dt) {
  for (var i = 0; i < n; i++) {
    pos[i] = pos[i] + vel[i] * dt;
  }
}

void matchIL$structStep(FlowGraph graph) => _expectVersioned(graph);

void matchIL$particles(FlowGraph graph) => _expectVersioned(graph);
void matchIL$aos(FlowGraph graph) => _expectVersioned(graph);
void matchIL$mat(FlowGraph graph) => _expectVersioned(graph);
void matchIL$constantBound(FlowGraph graph) => _expectVersioned(graph);

void matchIL$gather(FlowGraph graph) {
  // A block with all four bones loads and no check (the combined guard's fast
  // side), and the slow side with the four original checks in order.
  var fastBlocks = 0;
  var slowBlocks = 0;
  for (final block in graph.blocks()) {
    final ops = [for (final i in block['is'] ?? const []) i['o'] as String];
    final loads = ops.where((o) => o == 'LoadIndexed').length;
    final checks = ops.where((o) => o == 'GenericCheckBound').length;
    if (loads >= 4 && checks == 0) fastBlocks++;
    if (checks == 4 && loads == 0) slowBlocks++;
  }
  if (fastBlocks == 0) throw 'gather: no check-free block with the 4 loads';
  if (slowBlocks == 0) throw 'gather: no slow path with the 4 checks';
}

void _expectVersioned(FlowGraph graph) {
  final loops = _loops(graph);
  final fast = loops.where((l) => l.accesses > 0 && l.checks == 0);
  final slow = loops.where((l) => l.checks > 0);
  if (fast.isEmpty) {
    throw 'No check-free loop; loops: ${[for (final l in loops) l]}';
  }
  if (slow.isEmpty) {
    throw 'No checked loop left for when the guard fails';
  }
}

class _Loop {
  final List<int> blocks;
  final int checks, accesses;
  _Loop(this.blocks, this.checks, this.accesses);
  @override
  String toString() => 'B$blocks checks=$checks accesses=$accesses';
}

// Strongly connected components with more than one block (or a self edge).
List<_Loop> _loops(FlowGraph graph) {
  final blocks = {for (final b in graph.blocks()) b['b'] as int: b};
  final succ = <int, List<int>>{};
  for (final entry in blocks.entries) {
    final instrs = (entry.value['is'] ?? const []) as List;
    final last = instrs.isEmpty ? null : instrs.last;
    succ[entry.key] = [
      for (final s in (last?['s'] ?? const []) as List) s as int,
    ];
  }
  var index = 0;
  final idx = <int, int>{}, low = <int, int>{};
  final stack = <int>[], onStack = <int>{};
  final result = <_Loop>[];
  void strong(int v) {
    idx[v] = low[v] = index++;
    stack.add(v);
    onStack.add(v);
    for (final w in succ[v] ?? const <int>[]) {
      if (!idx.containsKey(w)) {
        strong(w);
        low[v] = low[v]! < low[w]! ? low[v]! : low[w]!;
      } else if (onStack.contains(w)) {
        low[v] = low[v]! < idx[w]! ? low[v]! : idx[w]!;
      }
    }
    if (low[v] == idx[v]) {
      final comp = <int>[];
      int w;
      do {
        w = stack.removeLast();
        onStack.remove(w);
        comp.add(w);
      } while (w != v);
      final selfLoop = succ[v]?.contains(v) ?? false;
      if (comp.length > 1 || selfLoop) {
        var checks = 0, accesses = 0;
        for (final b in comp) {
          for (final i in (blocks[b]?['is'] ?? const []) as List) {
            final o = i['o'];
            if (o == 'GenericCheckBound') checks++;
            if (o == 'LoadIndexed' || o == 'StoreIndexed') accesses++;
          }
        }
        result.add(_Loop(comp, checks, accesses));
      }
    }
  }

  for (final b in blocks.keys) {
    if (!idx.containsKey(b)) strong(b);
  }
  return result;
}

void main() {
  final px = Float32List(64), py = Float32List(64);
  final vx = Float32List(64)..fillRange(0, 64, 1);
  final vy = Float32List(64)..fillRange(0, 64, 2);
  particles(px, py, vx, vy, 2, 64);
  Expect.equals(1.0, px[63]);
  Expect.equals(2.0, py[0]);

  final a = Float32List(16 * 8);
  for (var i = 0; i < a.length; i++) {
    a[i] = i.toDouble();
  }
  aos(a, 16);
  Expect.equals(0.0 + 4, a[0]);
  Expect.equals(121.0 + 125, a[121]);

  final v = Float32List(16)..fillRange(0, 16, 1);
  final m = Float32List(16 * 4)..fillRange(0, 64, 1);
  final o = Float32List(16 * 4);
  mat(v, m, o, 4);
  Expect.equals(4.0, o[51]);
  Expect.equals(0.0, o[63]);

  final da = Float64List(64)..fillRange(0, 64, 2);
  Expect.equals(64.0 * 4, constantBound(da, da));

  final sp = StructList<V3>.filled(8, const V3(0, 0, 0));
  final sv = StructList<V3>.filled(8, const V3(1, 2, 4));
  structStep(sp, sv, 8, 0.5);
  structStep(sp, sv, 8, 0.5);
  Expect.equals(const V3(1, 2, 4), sp[7]);
  Expect.throws<RangeError>(() => structStep(sp, StructList<V3>.filled(4, const V3(0, 0, 0)), 8, 1));
  Expect.equals(const V3(1, 2, 4), sp[4]); // unchanged: vel[4] threw first
  Expect.equals(const V3(1, 2, 4), sp[3]); // vel is zero, so pos[3] is unchanged too

  final bones = Float32List(64)..fillRange(0, 64, 1);
  final idx = Uint8List.fromList([0, 15, 3]);
  Expect.equals(30.0, gather(bones, idx, 3));
}
