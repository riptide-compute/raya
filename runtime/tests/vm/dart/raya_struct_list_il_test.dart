// Raya (SP-005) guarding test: reading and writing StructList<C> elements
// of a @pragma('raya:value') class in a loop allocates nothing and leaves no
// bounds checks (one index check per access, in its throwing branch).

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

import 'raya_struct_list_lib.dart';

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

@pragma('raya:value')
final class Particle {
  const Particle(this.pos, this.vel);
  final V3 pos, vel;
  @override
  bool operator ==(Object o) => o is Particle && o.pos == pos && o.vel == vel;
  @override
  int get hashCode => Object.hash(pos, vel);
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void integrate(StructList<Particle> l, double dt) {
  for (var i = 0; i < l.length; i++) {
    final p = l[i];
    l[i] = Particle(p.pos + p.vel * dt, p.vel);
  }
}

void matchIL$integrate(FlowGraph graph) {
  for (var block in graph.blocks()) {
    for (var instr in block['is']) {
      final op = instr['o'];
      if (op == 'CheckBounds' || op == 'GenericCheckBound') {
        throw 'Found a bounds check: $instr';
      }
      if (op == 'AllocateObject' && !'$instr'.contains('IndexError')) {
        throw 'Found an allocation: $instr';
      }
    }
  }
}

void main() {
  final l = StructList<Particle>.filled(8, const Particle(V3(0, 0, 0), V3(1, 2, 4)));
  integrate(l, 0.5);
  integrate(l, 0.5);
  Expect.equals(const V3(1, 2, 4), l[7].pos);
}
