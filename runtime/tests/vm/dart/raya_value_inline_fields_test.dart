// Raya (SP-005) guarding test: fields of @pragma('raya:value') type in an
// ordinary class are stored inline (one slot per scalar field) in AOT; the
// program sees the same values, through getters, setters, constructors, field
// initializers, super and dynamic access.

import 'package:expect/expect.dart';
import 'package:vm/testing/il_matchers.dart';

@pragma('raya:value')
final class V3 {
  const V3(this.x, this.y, this.z);
  final double x, y, z;
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
  V3 operator *(double s) => V3(x * s, y * s, z * s);
  @override
  bool operator ==(Object o) => o is V3 && o.x == x && o.y == y && o.z == z;
  @override
  int get hashCode => Object.hash(x, y, z);
  @override
  String toString() => 'V3($x, $y, $z)';
}

@pragma('raya:value')
final class Frame {
  const Frame(this.origin, this.scale, this.id, this.visible);
  final V3 origin;
  final double scale;
  final int id;
  final bool visible;
  @override
  bool operator ==(Object o) =>
      o is Frame && o.origin == origin && o.scale == scale && o.id == id && o.visible == visible;
  @override
  int get hashCode => Object.hash(origin, scale, id, visible);
}

class Body {
  V3 pos;
  V3 vel;
  V3 acc = const V3(0, 0, -10); // field initializer
  final Frame frame;
  Body(this.pos, this.vel, this.frame);
  Body.atRest(V3 at) : pos = at, vel = const V3(0, 0, 0), frame = Frame(at, 1, 0, true);
  Body.redirect() : this.atRest(const V3(9, 9, 9));

  void step(double dt) {
    vel = vel + acc * dt;
    pos = pos + vel * dt;
  }
}

class Rocket extends Body {
  Rocket() : super(const V3(0, 0, 0), const V3(0, 0, 100), const Frame(V3(1, 1, 1), 2, 7, false));
  @override
  void step(double dt) {
    super.step(dt);
    acc = super.pos.z > 50 ? const V3(0, 0, -20) : acc;
  }
}

abstract interface class HasPos {
  V3 get pos;
}

class Marker implements HasPos {
  @override
  final V3 pos;
  Marker(this.pos);
}

@pragma('vm:never-inline')
@pragma('vm:testing:print-flow-graph')
void simulate(Body b, int steps) {
  for (var i = 0; i < steps; i++) {
    b.vel = b.vel + b.acc * 0.5;
    b.pos = b.pos + b.vel * 0.5;
  }
}

void matchIL$simulate(FlowGraph graph) {
  for (var block in graph.blocks()) {
    for (var instr in block['is']) {
      if (instr['o'] == 'AllocateObject') throw 'Found an allocation: $instr';
    }
  }
}

void main() {
  final b = Body(const V3(1, 2, 3), const V3(0, 0, 1), const Frame(V3(4, 5, 6), 0.5, 3, true));
  Expect.equals(const V3(1, 2, 3), b.pos);
  Expect.equals(const V3(0, 0, -10), b.acc);
  Expect.equals(const Frame(V3(4, 5, 6), 0.5, 3, true), b.frame);
  b.step(0.5);
  Expect.equals(const V3(0, 0, -4), b.vel);
  Expect.equals(const V3(1, 2, 1), b.pos);

  final r = Body.atRest(const V3(7, 8, 9));
  Expect.equals(const V3(7, 8, 9), r.frame.origin);
  Expect.equals(const V3(0, 0, -10), r.acc);
  Expect.equals(const V3(9, 9, 9), Body.redirect().pos);

  final rocket = Rocket();
  for (var i = 0; i < 10; i++) {
    rocket.step(0.1);
  }
  Expect.isTrue(rocket.pos.z > 50);
  Expect.equals(const V3(0, 0, -20), rocket.acc);
  Expect.equals(7, rocket.frame.id);
  Expect.isFalse(rocket.frame.visible);

  final dynamic d = b;
  Expect.equals(b.pos, d.pos);
  d.pos = const V3(-1, -1, -1);
  Expect.equals(const V3(-1, -1, -1), b.pos);
  Expect.throws<TypeError>(() => d.pos = 'not a V3');

  final List<HasPos> all = [Marker(const V3(1, 0, 0)), Marker(const V3(0, 1, 0))];
  Expect.equals(const V3(1, 1, 0), all[0].pos + all[1].pos);

  final s = Body(const V3(0, 0, 0), const V3(0, 0, 0), const Frame(V3(0, 0, 0), 1, 0, true));
  simulate(s, 4);
  // vel: -5, -10, -15, -20; pos: -2.5, -7.5, -15, -25.
  Expect.equals(const V3(0, 0, -25), s.pos);
}
