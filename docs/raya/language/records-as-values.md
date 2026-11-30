# Records as values

> **Status:** in `main` (patch SP-007, "allocation-free engine loops", in
> [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)). No flag and no new syntax: this is how the AOT compiler
> treats the records you already write.

Records (`(1.0, 2.0)`, `(min: 1, max: 9)`) are the language's built-in way to group a few values without declaring
a class. In Raya's AOT compiler they are also **values**: a record carried around a loop lives in registers,
not on the heap.

- [Why](#why)
- [A loop-carried record](#a-loop-carried-record)
- [Named records](#named-records)
- [What the compiler does](#what-the-compiler-does)
- [Loops over typed data](#loops-over-typed-data)
- [Writing code that stays allocation-free](#writing-code-that-stays-allocation-free)

## Why

The language already says records have no identity: two records with equal fields are equal, and
`identical` on records is not something you can rely on. A plain VM still allocates a new record object
every time you build one. In a loop that updates a pair of numbers, that is one allocation per iteration, for
data that would fit in two registers.

Raya uses the freedom the language already gives. Because a record has no identity, the AOT compiler
treats it like a [value class](value-classes.md): it splits the record into its fields and allocates only
where the record escapes. You get value-class performance from code that needs no declaration at all.

## A loop-carried record

<!-- run: raya run -->
```raya
(double, double) rotate((double, double) p, double c, double s) =>
    (p.$1 * c - p.$2 * s, p.$1 * s + p.$2 * c);

void main() {
  var p = (1.0, 0.0);
  for (var i = 0; i < 4; i++) {
    p = rotate(p, 0.0, 1.0); // A quarter turn each time.
  }
  print(p);
  print(p == (1.0, 0.0));
}
```

```text
(1.0, -0.0)
true
```

Four quarter turns bring the point back to where it started. (The `-0.0` is ordinary floating-point
arithmetic: `0.0 * -1.0`. It is equal to `0.0`, so the comparison is `true`.)

In AOT code, `rotate` is inlined (it is small and takes and returns a record) and `p` becomes two `double`
variables: the loop allocates no record. This exact loop shape is in the patch's guarding test, which
checks that no record allocation is left.

## Named records

Named records work the same way. Destructuring with a pattern is a natural way to return several results:

<!-- run: raya run -->
```raya
({double min, double max, double mean}) stats(List<double> xs) {
  var lo = double.infinity, hi = double.negativeInfinity, sum = 0.0;
  for (final x in xs) {
    if (x < lo) lo = x;
    if (x > hi) hi = x;
    sum += x;
  }
  return (min: lo, max: hi, mean: sum / xs.length);
}

void main() {
  final (:min, :max, :mean) = stats([3.0, 1.0, 4.0, 1.0, 5.0]);
  print('min $min, max $max, mean $mean');

  var r = (a: 0, b: 1, c: 2);
  for (var i = 0; i < 6; i++) {
    r = (a: r.b, b: r.c, c: r.a + 1);
  }
  print(r);
}
```

```text
min 1.0, max 5.0, mean 2.8
(a: 2, b: 3, c: 4)
```

## What the compiler does

You don't need this to use records. It explains what to expect from `raya compile exe`. In `raya run` (JIT)
records are ordinary objects; the results are the same.

- **Splitting.** A record or value class that flows around a loop is split into one variable per field.
  Splitting repeats until nothing is left to split, so records of value classes and value classes holding
  records are flattened too.
- **Allocation at the escape.** If a record escapes (stored in a list, passed to a function the compiler
  doesn't inline, captured by a closure), it is allocated at that point. When the escapes are on paths
  that don't repeat, the hot path allocates nothing. The compiler never adds allocations to any path and
  never moves one into an inner loop.
- **Inlining small carriers.** A small function (up to 1,500 characters of source) that takes or returns a
  record or value class is always inlined, so values don't have to be built just to cross a call.

## Loops over typed data

The same patch removes another hidden allocation. A `for`-in loop or a `forEach` call over a typed-data
list (`Float64List`, `Int32List`, ...) normally creates an iterator and boxes each `double` element. Raya's
front end rewrites both into an indexed loop, reading `length` once (typed-data lists have a fixed length,
so the program means the same thing). There is no iterator, no boxed element, and the closure can be
inlined.

<!-- run: raya run -->
```raya
import 'raya:typed_data';

void main() {
  final samples = Float64List.fromList([0.5, 1.5, 2.5, 3.5]);
  var sum = 0.0;
  for (final x in samples) {
    sum += x;
  }
  var squares = 0.0;
  samples.forEach((x) {
    squares += x * x;
  });
  print('$sum $squares');
}
```

```text
8.0 21.0
```

Write the loop the readable way; the rewrite gives it the cost of the indexed one.

## Writing code that stays allocation-free

- **Prefer records and value classes for small groups of numbers** in hot code, instead of small ordinary
  classes. An ordinary class has identity, so the compiler must allocate it.
- **Keep escapes off the hot path.** Storing a record in a list inside the loop allocates every iteration.
  Storing it once after the loop, or on a rare branch, costs one allocation there.
- **Keep helpers small.** A helper that takes or returns a record and stays under the inlining limit is
  free. A large one is a call, and the record must be built to cross it.
- **There is no arena allocator.** A region allocator (`Arena.run`) was considered and rejected: without
  lifetimes in the language it isn't safe.

## See also

- [Value classes](value-classes.md): the same treatment for a class you declare, with checked rules and
  generated `==`.
