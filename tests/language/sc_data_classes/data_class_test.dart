// Splart (SP-004): `data class` guarding test (#1065).
// SharedOptions=--enable-experiment=sc-data-classes

import 'package:expect/expect.dart';

data class Point(final int x, final int y, {final String? label});

data class Pair<A, B>(final A first, final B second);

data class Money({required final int minor, final String currency = 'USD'}) {
  String get display => '$currency $minor';
}

data class Custom(final int v) {
  @override
  String toString() => 'custom $v';
}

data class Empty();

data class Cfg<T extends Comparable<T>>(
  final Map<String, List<int>> table,
  final T key, [
  final int? n,
]);

void main() {
  final p = Point(1, 2, label: 'a');
  Expect.equals('Point(x: 1, y: 2, label: a)', '$p');
  Expect.equals(p, Point(1, 2, label: 'a'));
  Expect.notEquals(p, Point(1, 3, label: 'a'));
  Expect.equals(p.hashCode, Point(1, 2, label: 'a').hashCode);
  Expect.equals(Point(1, 5, label: 'a'), p.copyWith(y: 5));
  Expect.equals(Point(1, 2), p.copyWith(label: null));
  Expect.equals(p, p.copyWith());
  Expect.isFalse(identical(p, p.copyWith()));

  final q = Pair<int, String>(1, 'one');
  Expect.equals(Pair<int, String>(1, 'two'), q.copyWith(second: 'two'));
  Expect.notEquals(Pair<int, Object>(1, 'one'), q, 'runtime type is part of ==');

  final m = Money(minor: 250);
  Expect.equals('USD 250', m.display);
  Expect.equals('EUR', m.copyWith(currency: 'EUR').currency);

  Expect.equals('custom 3', '${Custom(3)}');
  Expect.equals(Custom(3), Custom(3));
  Expect.equals(Empty(), Empty());
  Expect.equals(Empty(), Empty().copyWith());

  final c = Cfg<String>({'a': [1, 2]}, 'k', 3);
  Expect.isNull(c.copyWith(n: null).n);
  Expect.equals(3, c.copyWith().n);
  Expect.throws<TypeError>(() => c.copyWith(n: 'bad'));
}
