# Language tour

Raya's language is Dart 3.13's language plus a few additions. Everything Dart has works the same way;
[Coming from Dart](../coming-from-dart.md) lists the few names that changed. This page shows each
addition in one short example and links to its full page.

| Addition | What it is for | How to turn it on | In the 0.0.1 SDK |
|---|---|---|---|
| [Value classes](#value-classes) | Small immutable types (vectors, colours, money) with no allocation in hot loops | `@pragma('raya:value')`, no flag | Yes |
| [Records as values](#records-as-values) | The same, for the records you already write | Nothing; automatic in AOT code | Yes |
| [Data classes](#data-classes) | `==`, `hashCode`, `toString`, `copyWith`, JSON, written for you | `--enable-experiment=raya-data-classes` | Yes |
| [Shared data](#shared-data) | One field for all isolates, with a mutex | `raya --experimental-shared-data run` | Yes |
| [Const functions](#const-functions) | Functions the compiler runs to build constants | `--enable-experiment=raya-const-functions` | No, merged after it |

Two rules hold for all of them. **Nothing changes meaning without your say-so**: new syntax stays behind an
experiment flag, and the optimizations give the same results as code without them. **Stock Dart can still
run the code**: pragmas are ignored there, so a value class is an ordinary class in Dart, only slower.

## Value classes

A class marked `@pragma('raya:value')` has no identity: two instances with equal fields are the same
value. That lets the AOT compiler keep it in registers instead of allocating it. Equality is generated if
you don't write it.

<!-- run: raya run -->
```raya
@pragma('raya:value')
final class Money {
  const Money(this.cents);
  final int cents;
  Money operator +(Money o) => Money(cents + o.cents);
}

void main() {
  var total = const Money(0);
  for (var i = 0; i < 3; i++) {
    total = total + const Money(250);
  }
  print(total.cents);
  print(total == Money(750));
}
```

```text
750
true
```

Full page: [Value classes](value-classes.md).

## Records as values

Records already have no identity in Dart. Raya's AOT compiler takes advantage of it: a record carried
around a loop becomes one variable per field, and is only allocated where it escapes.

<!-- run: raya run -->
```raya
void main() {
  var fib = (0, 1);
  for (var i = 0; i < 10; i++) {
    fib = (fib.$2, fib.$1 + fib.$2);
  }
  print(fib);
}
```

```text
(55, 89)
```

In code compiled with `raya compile exe`, `fib` is two `int` variables; the loop allocates nothing.

Full page: [Records as values](records-as-values.md). The performance side is in
[Allocation-free loops](../performance/allocation-free-loops.md).

## Data classes

`data class` declares a class and its constructor in one line, and generates `==`, `hashCode`,
`toString`, `copyWith`, `toJson` and `fromJson`, with no code generator.

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class User(final String name, final int age);

void main() {
  final u = User('Ada', 36);
  print(u);
  print(u.copyWith(age: 37));
  print(u.toJson());
  print(User.fromJson({'name': 'Ada', 'age': 36}) == u);
}
```

```text
User(name: Ada, age: 36)
User(name: Ada, age: 37)
{name: Ada, age: 36}
true
```

Full page: [Data classes](data-classes.md).

## Shared data

A top-level or static field marked `@pragma('vm:shared')` is one field for the whole process instead of
one per isolate. `raya:concurrent` provides `Mutex` and `ConditionVariable`.

```raya-fragment
@pragma('vm:shared')
final Int64List hits = Int64List(1);

@pragma('vm:shared')
final Mutex lock = Mutex();

void work(int n) {
  for (var i = 0; i < n; i++) {
    lock.runLocked(() => hits[0]++);
  }
}
```

Full page, with runnable examples: [Shared data](shared-data.md).

## Const functions

A function marked `const` runs at compile time when a constant expression calls it, so tables and other
fixed values are computed by the compiler from ordinary code. Merged into `main` after the 0.0.1 SDK.

```raya-fragment
const int square(int x) => x * x;

const List<int> squaresUpTo(int n) => [for (var i = 0; i < n; i++) square(i)];

const List<int> squares = squaresUpTo(8); // [0, 1, 4, 9, 16, 25, 36, 49], built by the compiler
```

Full page: [Const functions](const-functions.md).

## Also worth knowing

- [Exact maths](../exact-maths.md): how to make geometric tests exact with integers, and why floating
  point gets boundary cases wrong.
- [Experiments and VM flags](../tools/experiments.md): every flag, where it goes, and its status.
