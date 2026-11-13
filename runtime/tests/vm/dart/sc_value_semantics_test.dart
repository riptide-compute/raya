// Splart (SP-002) guarding test: phi splitting for @pragma('sc:value')
// classes keeps results identical in every shape it must handle or refuse.

import 'package:expect/expect.dart';

@pragma('sc:value')
final class P2 {
  const P2(this.x, this.y);
  final double x, y;
  P2 operator +(P2 o) => P2(x + o.x, y + o.y);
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
    if (i == 2) escape(p); // The phi escapes: must not be split.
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
}
