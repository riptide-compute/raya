// Raya (SP-004): `data class const` gives a data class a const primary
// constructor. Const instances are canonicalized and use the synthesized
// ==, hashCode, toString and copyWith like any other instance.
// SharedOptions=--enable-experiment=raya-data-classes

import 'package:expect/expect.dart';

data class const Point(final int x, final int y, {final String? label});

data class const Box<T>(final T value, final List<T> items);

data class const Creds(final String id, final String secret, {final String? token}) {
  static const Creds none = Creds('', '');

  @override
  String toString() => 'Creds(id: $id, secret: ***)';
}

data class const Unit();

class Shape {
  const Shape();
}

data class const Circle(final double r) extends Shape;

const p1 = Point(1, 2, label: 'a');
const p2 = Point(1, 2, label: 'a');

String describe([Point p = const Point(0, 0)]) => '$p';

String match(Object o) => switch (o) {
  const Point(1, 2, label: 'a') => 'p1',
  Point(x: 0) => 'on the y axis',
  _ => 'other',
};

void main() {
  // Canonicalization.
  Expect.isTrue(identical(p1, p2));
  Expect.isTrue(identical(const Point(3, 4), const Point(3, 4)));
  Expect.isFalse(identical(const Point(3, 4), const Point(3, 5)));
  Expect.isTrue(identical(const Box(1, [1, 2]), const Box(1, [1, 2])));
  Expect.isTrue(identical(const Unit(), const Unit()));
  Expect.isTrue(identical(Creds.none, const Creds('', '')));

  // == and hashCode between const and non-const instances.
  final runtime = Point(1, 2, label: 'a');
  Expect.isFalse(identical(p1, runtime));
  Expect.equals(p1, runtime);
  Expect.equals(p1.hashCode, runtime.hashCode);
  Expect.notEquals(p1, const Point(1, 2));
  Expect.equals(const Unit(), Unit());
  Expect.equals(const Unit().hashCode, Unit().hashCode);
  Expect.equals(const Circle(1.5), Circle(1.5));
  Expect.type<Shape>(const Circle(1.5) as Object);
  // Box compares its list by content, const or not.
  Expect.equals(const Box(1, [1, 2]), Box(1, const [1, 2]));
  Expect.equals(const Box(1, [1, 2]), Box(1, [1, 2]));
  Expect.equals(const Box(1, [1, 2]).hashCode, Box(1, [1, 2]).hashCode);
  Expect.notEquals(const Box(1, [1, 2]), Box(1, [2, 1]));

  // Const instances as map keys and set elements (non-const collections).
  final seen = <Point>{p1, runtime, const Point(1, 2)};
  Expect.equals(2, seen.length);
  Expect.equals('a', {p1: 'a'}[Point(1, 2, label: 'a')]);

  // toString, including a class's own.
  Expect.equals('Point(x: 1, y: 2, label: a)', '$p1');
  Expect.equals('Creds(id: k, secret: ***)', '${const Creds('k', 's')}');
  Expect.equals('Point(x: 0, y: 0, label: null)', describe());

  // copyWith from a const instance builds a new, non-canonical instance.
  final moved = p1.copyWith(y: 5);
  Expect.equals(const Point(1, 5, label: 'a'), moved);
  Expect.isFalse(identical(const Point(1, 5, label: 'a'), moved));
  Expect.equals(const Point(1, 2), p1.copyWith(label: null));
  Expect.equals(p1, p1.copyWith());
  Expect.isFalse(identical(p1, p1.copyWith()));
  Expect.equals('t', Creds.none.copyWith(token: 't').token);
  Expect.equals(const Box(2, [1, 2]), const Box(1, [1, 2]).copyWith(value: 2));
  Expect.throws<TypeError>(() => p1.copyWith(x: 'one'));

  // Constant and object patterns.
  Expect.equals('p1', match(Point(1, 2, label: 'a')));
  Expect.equals('on the y axis', match(const Point(0, 9)));
  Expect.equals('other', match(const Unit()));
}
