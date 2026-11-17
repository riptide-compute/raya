// Copyright (c) 2026, SplitClub. Raya: data class == and hashCode compare
// List, Set and Map fields by content.
// SharedOptions=--enable-experiment=raya-data-classes

import 'package:expect/expect.dart';

data class Tag(final String label);

data class Bag(
  final List<int> numbers,
  final Set<String> names,
  final Map<String, List<Tag>> groups,
  final Object? extra,
  final int plain,
);

void main() {
  Bag make() => Bag(
    [1, 2, 3],
    {'a', 'b'},
    {
      'x': [Tag('t')],
    },
    [
      {'k': 1},
    ],
    7,
  );
  final a = make();
  final b = make();
  Expect.isFalse(identical(a.numbers, b.numbers));
  Expect.equals(a, b);
  Expect.equals(a.hashCode, b.hashCode);

  // Sets and maps ignore order; lists don't.
  Expect.equals(
    Bag([1], {'a', 'b'}, {}, null, 0),
    Bag([1], {'b', 'a'}, {}, null, 0),
  );
  Expect.equals(
    Bag([1], {'a', 'b'}, {}, null, 0).hashCode,
    Bag([1], {'b', 'a'}, {}, null, 0).hashCode,
  );
  Expect.notEquals(
    Bag([1, 2], {}, {}, null, 0),
    Bag([2, 1], {}, {}, null, 0),
  );

  // Content differences anywhere make them unequal.
  Expect.notEquals(a, a.copyWith(numbers: [1, 2]));
  Expect.notEquals(
    a,
    a.copyWith(
      groups: {
        'x': [Tag('u')],
      },
    ),
  );
  Expect.notEquals(
    a,
    a.copyWith(
      extra: [
        {'k': 2},
      ],
    ),
  );
  Expect.notEquals(a, a.copyWith(plain: 8));
}
