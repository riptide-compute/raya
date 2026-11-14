// Splorbird linker guard: the release's library.

String version() => 'release';

int _secret(int x) => x * 10;

// _secret is small and inlined here: a patch to _secret must interpret reveal too.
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
  double area() => 3.0 * r * r;
}

class Square extends Shape {
  final double side;
  Square(this.side);
  @override
  String get name => 'square';
  @override
  @pragma('vm:never-inline')
  double area() => side * side;
}

// Unboxed calling conventions (TFA: always doubles / ints).
@pragma('vm:never-inline')
double scale(double x, double k) => x * k;

@pragma('vm:never-inline')
int mix(int a, int b) => (a * 31 + b) & 0xffff;

class Vec {
  final double x, y, z;
  const Vec(this.x, this.y, this.z);
  @pragma('vm:never-inline')
  double dot(Vec o) => x * o.x + y * o.y + z * o.z;
}

@pragma('vm:never-inline')
double measure(List<double> v) {
  final a = Vec(v[0], v[1], v[2]);
  return a.dot(a);
}

class Counter {
  int _n;
  int _extra = 0;
  Counter(this._n);
  int get value => _n;
  int get twice => _n * 2;
  @pragma('vm:never-inline')
  void bump(int by) {
    _n += by;
  }

  @pragma('vm:never-inline')
  String describe() => 'Counter($_n)';
}

@pragma('vm:never-inline')
String greet(String who) => 'hello $who';

@pragma('vm:never-inline')
int parse(String s) => int.parse(s);

@pragma('vm:never-inline')
int safeParse(String s) => s.length;
