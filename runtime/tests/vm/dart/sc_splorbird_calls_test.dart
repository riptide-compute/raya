// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Splart (SP-009, Splorbird): with --splorbird-patchable-calls, AOT static
// calls to app functions go through the target's Function object (so an iOS
// code-push patch can redirect them to the interpreter). Without a patch the
// program must behave exactly as with direct calls: every call shape here.

// VMOptions=--splorbird-patchable-calls

import 'package:expect/expect.dart';

@pragma('vm:never-inline')
int add(int a, int b) => a + b;

@pragma('vm:never-inline')
double scale(double x, [double by = 2.0]) => x * by;

@pragma('vm:never-inline')
String named({required String a, String b = '-'}) => '$a$b';

@pragma('vm:never-inline')
List<T> pair<T>(T a, T b) => <T>[a, b];

@pragma('vm:never-inline')
int fib(int n) => n < 2 ? n : fib(n - 1) + fib(n - 2);

@pragma('vm:never-inline')
Never fail(String why) => throw StateError(why);

@pragma('vm:never-inline')
Future<int> later(int x) async {
  await null;
  return x + 1;
}

@pragma('vm:never-inline')
Iterable<int> squares(int n) sync* {
  for (var i = 0; i < n; i++) {
    yield i * i;
  }
}

int _counter = 0;
int get counter => _counter;
set counter(int v) => _counter = v;

class Point {
  final double x, y;
  Point(this.x, this.y);
  factory Point.origin() => Point(0, 0);
  @pragma('vm:never-inline')
  double dot(Point o) => x * o.x + y * o.y;
  @pragma('vm:never-inline')
  static Point mid(Point a, Point b) => Point((a.x + b.x) / 2, (a.y + b.y) / 2);
}

class Base {
  @pragma('vm:never-inline')
  String who() => 'base';
}

class Derived extends Base {
  @override
  @pragma('vm:never-inline')
  String who() => 'derived/${super.who()}';
}

main() async {
  Expect.equals(5, add(2, 3));
  Expect.equals(3.0, scale(1.5));
  Expect.equals(6.0, scale(1.5, 4.0));
  Expect.equals('x-', named(a: 'x'));
  Expect.equals('xy', named(a: 'x', b: 'y'));
  Expect.listEquals(<String>['a', 'b'], pair<String>('a', 'b'));
  Expect.isTrue(pair<int>(1, 2) is List<int>);
  Expect.equals(6765, fib(20));
  Expect.throws<StateError>(() => fail('boom'), (e) => e.message == 'boom');
  try {
    fail('trace');
  } on StateError catch (e, st) {
    Expect.equals('trace', e.message);
    Expect.isTrue(st.toString().contains('fail'), '$st');
  }
  Expect.equals(42, await later(41));
  Expect.listEquals([0, 1, 4, 9], squares(4).toList());
  counter = 7;
  Expect.equals(7, counter);
  final p = Point(1, 2), q = Point.origin();
  Expect.equals(0.0, p.dot(q));
  Expect.equals(5.0, p.dot(p));
  Expect.equals(0.5, Point.mid(p, q).x);
  Expect.equals('derived/base', Derived().who());
  final f = add, g = Point.mid;
  Expect.equals(9, f(4, 5));
  Expect.equals(1.0, g(p, Point(1, 0)).x);
  var s = 0;
  for (var i = 0; i < 100000; i++) {
    s = add(s, i & 7);
  }
  Expect.equals(350000, s);
}
