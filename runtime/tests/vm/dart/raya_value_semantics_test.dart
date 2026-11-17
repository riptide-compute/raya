// Raya (SP-002) guarding test: phi splitting for @pragma('raya:value')
// classes keeps results identical in every shape it must handle or refuse.

import 'package:expect/expect.dart';

@pragma('raya:value')
final class P2 {
  const P2(this.x, this.y);
  final double x, y;
  P2 operator +(P2 o) => P2(x + o.x, y + o.y);
}

// A value class with its own `==`: escaping phis are split and the instance
// re-allocated where it escapes. `==` must be unaffected; `identical` is
// unspecified for value classes (like numbers) and is not tested here.
@pragma('raya:value')
final class Q {
  const Q(this.a, this.b);
  final int a;
  final String b;
  Q next() => Q(a + 1, b);
  @override
  bool operator ==(Object o) => o is Q && o.a == a && o.b == b;
  @override
  int get hashCode => Object.hash(a, b);
}

// No `==` of its own: the front end generates a field-wise `==` and
// `hashCode` (B3), so it is split and re-allocated like Q.
@pragma('raya:value')
final class NoEq {
  const NoEq(this.a);
  final int a;
}

@pragma('vm:never-inline')
Q escapesEveryIteration(int n) {
  var q = const Q(0, 'q');
  for (var i = 0; i < n; i++) {
    escape(q); // The loop-carried phi escapes here.
    q = q.next();
  }
  escape(q);
  escape(q); // Same block: one re-allocation shared by both uses.
  return q;
}

@pragma('vm:never-inline')
NoEq noEq(int n) {
  var p = const NoEq(7);
  for (var i = 0; i < n; i++) {
    if (i == n) p = NoEq(p.a + 1); // Never taken.
  }
  return p;
}

@pragma('vm:never-inline')
bool sameKeyInMap(int n) {
  final map = <Q, int>{};
  var q = const Q(0, 'k');
  for (var i = 0; i < n; i++) {
    map[q] = i; // Escapes into a map; `==`/`hashCode` find the same key.
  }
  return map.length == 1 && map[const Q(0, 'k')] == n - 1;
}

final class Plain {
  const Plain(this.x);
  final double x;
}

final List<Object> sink = [];

@pragma('vm:never-inline')
void escape(Object o) => sink.add(o);

@pragma('vm:never-inline')
double nested(int n) {
  var outer = const P2(0, 0);
  for (var i = 0; i < n; i++) {
    var inner = outer;
    for (var j = 0; j < 3; j++) {
      inner = inner + const P2(1, 2);
    }
    outer = inner;
  }
  return outer.x + outer.y;
}

@pragma('vm:never-inline')
P2 escapes(int n) {
  var p = const P2(0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const P2(1, 1);
    if (i == 2) escape(p); // Escapes: re-allocated at the escape.
  }
  return p;
}

@pragma('vm:never-inline')
double inTry(int n) {
  var p = const P2(0, 0);
  try {
    for (var i = 0; i < n; i++) {
      p = p + const P2(1, 0);
      if (i == 100) throw StateError('never');
    }
  } catch (_) {
    return -1;
  }
  return p.x;
}

@pragma('vm:never-inline')
double notValue(int n) {
  var p = const Plain(0);
  for (var i = 0; i < n; i++) {
    p = Plain(p.x + 1);
  }
  return p.x;
}

void main() {
  Expect.equals(30.0 + 60.0, nested(10));
  final p = escapes(5);
  Expect.equals(5.0, p.x);
  Expect.equals(3.0, (sink.single as P2).x);
  Expect.equals(7.0, inTry(7));
  Expect.equals(9.0, notValue(9));

  sink.clear();
  final q = escapesEveryIteration(3);
  Expect.equals(const Q(3, 'q'), q);
  Expect.listEquals(
      [Q(0, 'q'), Q(1, 'q'), Q(2, 'q'), Q(3, 'q'), Q(3, 'q')], sink);
  Expect.identical(sink[3], sink[4]); // One allocation per block.

  // The generated `==`: field-wise. `identical` with a value class static
  // type is compiled as `==` (B3), so it holds wherever the VM allocated.
  final noEq7 = noEq(5);
  Expect.equals(const NoEq(7), noEq7);
  Expect.isTrue(identical(const NoEq(7), noEq7));
  Expect.equals(const NoEq(7).hashCode, noEq7.hashCode);

  Expect.isTrue(sameKeyInMap(4));
}
