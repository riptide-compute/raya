// Splorbird linker guard: the patched library (same URI as the release's).

String version() => 'patch 2';

int _secret(int x) => x * 100;

// Unchanged; inlined _secret, so the linker interprets it too.
int reveal(int x) => _secret(x) + 1;

abstract class Shape {
  String get name;
  double area();
}

class Circle extends Shape {
  final double r;
  Circle(this.r);
  @override
  String get name => 'circle';
  @override
  @pragma('vm:never-inline')
  double area() => 3.25 * r * r;
}

class Square extends Shape {
  final double side;
  Square(this.side);
  @override
  String get name => 'square!';
  @override
  @pragma('vm:never-inline')
  double area() => side * side + 1.0;
}

@pragma('vm:never-inline')
double scale(double x, double k) => x * k + 0.25;

@pragma('vm:never-inline')
int mix(int a, int b) => (a * 33 + b) & 0xffff;

class Vec {
  final double x, y, z;
  const Vec(this.x, this.y, this.z);
  @pragma('vm:never-inline')
  double dot(Vec o) => x * o.x + y * o.y + z * o.z;
}

// Patched code calling an unchanged instance method with an unboxed
// convention (bound to its boxed forwarder).
@pragma('vm:never-inline')
double measure(List<double> v) {
  final a = Vec(v[0], v[1], v[2]);
  return a.dot(a) + a.dot(Vec(1.0, 0.0, 0.0));
}

class Counter {
  int _n;
  Counter(this._n);
  int get value => _n;
  int get twice => _n * 2;
  // Private field reads and writes from bytecode; a new private helper.
  @pragma('vm:never-inline')
  void bump(int by) {
    _n += _step(by);
  }

  int _step(int by) => by * 2;

  @pragma('vm:never-inline')
  String describe() => 'Counter#$_n';
}

String _exclaim(String s) => '$s!';

@pragma('vm:never-inline')
String greet(String who) => _exclaim('hi $who');

@pragma('vm:never-inline')
int parse(String s) => int.parse(s);

// Bytecode catching an exception thrown in AOT code (SP-014: no setjmp per call).
@pragma('vm:never-inline')
int safeParse(String s) {
  try {
    return parse(s) * 2;
  } on FormatException {
    return -1;
  }
}
