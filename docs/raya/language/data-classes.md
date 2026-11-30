# Data classes

> **Status:** in `main` (patch SP-004 in [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)), behind the
> experiment `raya-data-classes`. Pass `--enable-experiment=raya-data-classes` to `raya run`, `raya test`
> and `raya compile exe`, and enable it in `analysis_options.yaml` for the analyzer.

A data class is a class whose job is to hold some fields. You write the fields once, in a primary
constructor, and Raya writes `==`, `hashCode`, `toString` and `copyWith` for you.

- [Why](#why)
- [Declare one](#declare-one)
- [Named, optional and default parameters](#named-optional-and-default-parameters)
- [Collections compare by content](#collections-compare-by-content)
- [Const data classes](#const-data-classes)
- [Generic data classes](#generic-data-classes)
- [Writing your own members](#writing-your-own-members)
- [JSON](#json)
- [Rules and errors](#rules-and-errors)
- [Set up a project](#set-up-a-project)
- [Known gaps](#known-gaps)
- [Data class or value class?](#data-class-or-value-class)

## Why

Written by hand, a class that only holds data needs a constructor, an `==` that compares every field, a
`hashCode` that hashes the same fields, a `toString` for debugging, and usually a `copyWith`. That is five
places that must list the same fields in the same way. When you add a field and forget one of them, you
get a bug that no compiler error points to: two "equal" objects that aren't, or a map that can't find a key.

The usual fix is a code generator (Freezed, equatable, built_value), which means `build_runner`, generated
files and a `part` directive. A data class gives you the same members from the language itself, with no
generator, and they can never fall out of step with the fields.

## Declare one

`data class Name(...)` declares the class and its primary constructor in one line. Every parameter is a
`final` field.

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class Point(final int x, final int y);

void main() {
  final a = Point(3, 4);
  print(a);
  print(a == Point(3, 4));
  print(a.copyWith(y: 5));
  print({a, Point(3, 4)}.length);
}
```

```text
Point(x: 3, y: 4)
true
Point(x: 3, y: 5)
1
```

What you get:

| Member | What it does |
|---|---|
| `==` | `true` when the other object has the same runtime type and equal fields. |
| `hashCode` | Hashes the same fields, so equal objects hash equally (the set above has one element). |
| `toString()` | `Name(field: value, ...)`, in declaration order. |
| `copyWith(...)` | A new instance with the fields you name changed and the others kept. |

## Named, optional and default parameters

The primary constructor takes every kind of parameter an ordinary constructor takes. The data class may also
have a body with extra members:

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class Money({required final int minor, final String currency = 'USD'}) {
  String get display => '$currency ${(minor / 100).toStringAsFixed(2)}';
}

data class Tag(final String label, [final int? weight]);

void main() {
  final price = Money(minor: 250);
  print(price);
  print(price.display);
  print(price.copyWith(currency: 'EUR'));

  final t = Tag('new', 3);
  print(t.copyWith(weight: null));
}
```

```text
Money(minor: 250, currency: USD)
USD 2.50
Money(minor: 250, currency: EUR)
Tag(label: new, weight: null)
```

Note the last line: `copyWith(weight: null)` sets the field to `null`. A hand-written `copyWith` usually
can't do that, because it uses `null` to mean "not given". The generated one tells the two apart.

## Collections compare by content

`==` on two lists is identity: `[1, 2] == [1, 2]` is `false`. That makes a hand-written `==` on a
class with a `List` field wrong unless you remember to compare element by element. Data classes compare
`List`, `Set` and `Map` fields by content, recursively. Lists compare in order; sets and maps compare in
any order. Fields typed `Object`, `dynamic` or a type parameter get the same treatment, because they may
hold a collection.

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class Basket(final List<String> items, final Set<String> tags);

void main() {
  final a = Basket(['apple', 'pear'], {'fruit', 'fresh'});
  final b = Basket(['apple', 'pear'], {'fresh', 'fruit'});
  print(a == b);
  print(a.hashCode == b.hashCode);
  print(a == Basket(['pear', 'apple'], {'fruit', 'fresh'}));
}
```

```text
true
true
false
```

The last comparison is `false` because the list order differs.

The fields are `final`, but a list inside one can still be changed through another reference. If you put
a data class in a set or use it as a map key, don't change its collections afterwards; its hash would
change under the set.

## Const data classes

`data class const Name(...)` gives the class a `const` primary constructor. Const instances are
canonicalized (one object per distinct value) and work in `const` contexts: default values, `switch`
cases, annotations.

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class const Point(final int x, final int y);

const origin = Point(0, 0);

String describe(Point p) => switch (p) {
  const Point(0, 0) => 'origin',
  Point(x: 0) => 'on the y axis',
  _ => 'somewhere else',
};

void main() {
  print(identical(origin, const Point(0, 0)));
  print(origin == Point(0, 0));
  print(describe(Point(0, 0)));
  print(describe(Point(0, 7)));
  print(describe(Point(2, 7)));
}
```

```text
true
true
origin
on the y axis
somewhere else
```

A const instance and a non-const one with the same fields are equal (`origin == Point(0, 0)`), even though
they are different objects. `Point(x: 0)` is an object pattern on the generated fields.

A const data class may extend a class that has a `const` constructor:
`data class const Circle(final double r) extends Shape;`.

## Generic data classes

Type parameters work as in any class. The runtime type is part of `==`, so a `Pair<int, Object>` is never
equal to a `Pair<int, String>`, even with the same fields:

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class Pair<A, B>(final A first, final B second);

void main() {
  final p = Pair<int, String>(1, 'one');
  print(p);
  print(p.copyWith(second: 'uno'));
  print(p == Pair<int, String>(1, 'one'));
  print(p == Pair<int, Object>(1, 'one'));
}
```

```text
Pair(first: 1, second: one)
Pair(first: 1, second: uno)
true
false
```

## Writing your own members

Any member you declare yourself wins over the generated one. A common reason is a `toString` that hides a
secret:

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class Credentials(final String user, final String secret) {
  @override
  String toString() => 'Credentials(user: $user, secret: ***)';
}

void main() {
  final c = Credentials('ada', 'hunter2');
  print(c);
  print(c == Credentials('ada', 'hunter2'));
}
```

```text
Credentials(user: ada, secret: ***)
true
```

`==`, `hashCode` and `copyWith` are still generated.

## JSON

Every non-generic data class also gets `Map<String, Object?> toJson()` and
`factory Name.fromJson(Map<String, Object?> json)`, written from the primary constructor's parameter
types. That replaces `json_serializable`, `build_runner` and the generated code they produce:

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
import 'raya:convert';

enum Size { small, large }

data class Item(final String name, final double price, final Size size, final DateTime at, final List<int> tags);

void main() {
  final i = Item('tea', 2, Size.large, DateTime.utc(2026, 11, 28), [1, 2]);
  final j = jsonEncode(i.toJson());
  print(j);
  final back = Item.fromJson(jsonDecode(j) as Map<String, Object?>);
  print(back);
  print(back == i);
}
```

```text
{"name":"tea","price":2.0,"size":"large","at":"2026-11-28T00:00:00.000Z","tags":[1,2]}
Item(name: tea, price: 2.0, size: Size.large, at: 2026-11-28 00:00:00.000Z, tags: [1, 2])
true
```

What the generated code does with each type:

| Field type | In JSON |
|---|---|
| `int`, `num`, `bool`, `String`, `Object` | As is |
| `double` | As is; `fromJson` also accepts a JSON integer |
| `DateTime` | An ISO 8601 string |
| An enum | Its `name` |
| `List`, `Set`, `Iterable`, `Map<String, T>` of these | Converted element by element |
| Another data class, or any class with `toJson()` and a one-argument `fromJson` | Its own `toJson()` / `fromJson` |
| `T?` | `null` stays `null` |

Keys are the field names. Two pragmas change them: `@pragma('raya:json-keys', 'snake_case')` on the class
for every field, and `@pragma('raya:json-key', 'name')` on one parameter. A named parameter with a default
keeps its default when the key is missing, and bad input is a `FormatException` that names the key:

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
@pragma('raya:json-keys', 'snake_case')
data class Account(
  final String displayName,
  @pragma('raya:json-key', 'id') final int accountNumber, {
  final bool active = true,
});

void main() {
  print(Account('Ada', 7).toJson());
  print(Account.fromJson({'display_name': 'Ada', 'id': 7}));
  try {
    Account.fromJson({'display_name': 1, 'id': 7});
  } on FormatException catch (e) {
    print(e.message);
  }
}
```

```text
{display_name: Ada, id: 7, active: true}
Account(displayName: Ada, accountNumber: 7, active: true)
Account.fromJson: 'display_name' should be String, got int
```

An enum with a value named `unknown` decodes names it doesn't know to that value, so a server can add enum
values without breaking older clients. If you declare `toJson` or `fromJson` yourself, yours is used and
that one isn't generated.

## Rules and errors

Every parameter of the primary constructor must be a `final` field. A data class is a value holder, so a
field that could change after construction would make `==` and `hashCode` unreliable.

<!-- run: raya run --enable-experiment=raya-data-classes -->
<!-- file: notfinal.ray -->
<!-- expect-exit: 254 -->
```raya
data class Point(int x, final int y);
void main() => print(Point(1, 2));
```

```text
notfinal.ray:1:18: Error: Expected 'final' before this.
data class Point(int x, final int y);
                 ^^^
```

Without the experiment flag, `data class` is not syntax at all, and the errors are parse errors. The first
one is:

```text
noflag.ray:1:1: Error: Variables must be declared using the keywords 'const', 'final', 'var' or a type name.
```

If you see that, add `--enable-experiment=raya-data-classes`.

## Set up a project

In a project, enable the experiment for the analyzer (and your IDE) in `analysis_options.yaml`:

```yaml
analyzer:
  enable-experiment:
    - raya-data-classes
```

and pass the flag to the commands that compile:

```sh
raya run --enable-experiment=raya-data-classes bin/main.ray
raya test --enable-experiment=raya-data-classes
raya compile exe --enable-experiment=raya-data-classes bin/main.ray -o main
```

A package that enables the experiment in its own `analysis_options.yaml` is analyzed with it when another
package depends on it, so you can publish data classes in a library.

## Known gaps

- **`copyWith` arguments are checked at run time, not by the analyzer.** `Point(1, 2).copyWith(x: 'one')`
  analyzes clean and throws a `TypeError` when it runs:
  `type 'String' is not a subtype of type 'int' in type cast`.
- **The formatter doesn't know data classes yet.** `raya format` refuses a file that contains one (with or
  without the experiment flag). Formatter support is phase 2 of the patch.
- **JSON is not generated for generic data classes** (`data class Box<T>(...)`). Write `toJson` and
  `fromJson` yourself for those.

## Data class or value class?

Both generate `==` and `hashCode`. They solve different problems.

| | Data class | [Value class](value-classes.md) |
|---|---|---|
| Purpose | Less code for classes that hold data | Speed: no allocation in hot loops |
| Identity | Ordinary object, has identity | None |
| Fields | Anything, including lists and maps | Numbers, `bool`, `String`, SIMD, other value classes |
| Generated | `==`, `hashCode`, `toString`, `copyWith` | `==`, `hashCode` |
| Needs a flag | `--enable-experiment=raya-data-classes` | No |

Use a data class for a user, an order, a config, a message. Use a value class for a vector, a colour, a
fixed-point number.
