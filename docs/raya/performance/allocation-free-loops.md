# Allocation-free loops

> **Status:** in `main` and in the 0.0.1 SDK (patches SP-002 and SP-007 in
> [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)). No flag. The effect is in AOT code: `raya compile exe`.

Most of the time in a numeric loop written with small objects (a vector, a point, a complex number) goes
to allocating those objects and collecting them again, not to the arithmetic. Raya's AOT compiler removes
those allocations for two kinds of values: [value classes](../language/value-classes.md) and
[records](../language/records-as-values.md). This page shows the difference on one loop, how to keep
your own loops in the fast shape, and how to check.

- [The same loop three ways](#the-same-loop-three-ways)
- [Why the ordinary class is slow](#why-the-ordinary-class-is-slow)
- [What keeps a loop allocation-free](#what-keeps-a-loop-allocation-free)
- [Measuring your own code](#measuring-your-own-code)
- [Turning it off](#turning-it-off)

## The same loop three ways

A point moves with a velocity that slowly changes. The loop runs 50 million times, written once with an
ordinary class, once with a value class, and once with records:

```raya-fragment
final class Vec {
  final double x, y;
  const Vec(this.x, this.y);
  Vec operator +(Vec o) => Vec(x + o.x, y + o.y);
  Vec scale(double k) => Vec(x * k, y * k);
}

@pragma('raya:value')
final class VVec {
  final double x, y;
  const VVec(this.x, this.y);
  VVec operator +(VVec o) => VVec(x + o.x, y + o.y);
  VVec scale(double k) => VVec(x * k, y * k);
}

typedef RVec = (double, double);

@pragma('vm:never-inline')
double withClass(int n) {
  var p = const Vec(0, 0);
  var v = const Vec(1, 0.5);
  for (var i = 0; i < n; i++) {
    p = p + v.scale(0.001);
    v = Vec(v.x * 0.9999, v.y + 0.00001);
  }
  return p.x + p.y;
}

@pragma('vm:never-inline')
double withValueClass(int n) {
  var p = const VVec(0, 0);
  var v = const VVec(1, 0.5);
  for (var i = 0; i < n; i++) {
    p = p + v.scale(0.001);
    v = VVec(v.x * 0.9999, v.y + 0.00001);
  }
  return p.x + p.y;
}

@pragma('vm:never-inline')
double withRecord(int n) {
  RVec p = (0, 0);
  RVec v = (1, 0.5);
  for (var i = 0; i < n; i++) {
    p = (p.$1 + v.$1 * 0.001, p.$2 + v.$2 * 0.001);
    v = (v.$1 * 0.9999, v.$2 + 0.00001);
  }
  return p.$1 + p.$2;
}

void main() {
  const n = 50000000;
  for (final (name, f) in [
    ('ordinary class', withClass),
    ('value class', withValueClass),
    ('record', withRecord),
  ]) {
    final sw = Stopwatch()..start();
    final r = f(n);
    print('$name: ${r.toStringAsFixed(6)} in ${sw.elapsedMilliseconds} ms');
  }
}
```

(`@pragma('vm:never-inline')` keeps each version a separate function so the timings don't mix.)

```sh
raya compile exe loop.ray -o loop
./loop
```

```text
ordinary class: 12525009.744938 in 890 ms
value class: 12525009.744938 in 76 ms
record: 12525009.744938 in 79 ms
```

Measured on an Apple M1 Pro under other load, so take the milliseconds as rough; across five runs the
value class and the record were 7 to 16 times faster than the ordinary class. All three print the same result, to the last digit: the optimization doesn't
change the arithmetic.

The only difference between `Vec` and `VVec` is the pragma. The record version needs no declaration at
all.

## Why the ordinary class is slow

Each iteration of `withClass` creates three `Vec` objects (`v.scale(...)`, the `+`, and the new `v`). That
is 150 million allocations, each one a few instructions plus, eventually, work for the garbage collector.
The compiler can't remove them, because an ordinary object has identity: some code could keep a
reference, or compare two with `identical`, and the program would notice that a "new" object was missing.

A value class or a record has no identity, so nothing can notice. The compiler splits each one into its
fields (`p` becomes two `double` variables), inlines the small operators, and the loop body is a handful
of floating-point instructions in registers.

You get the same answer either way, and in `raya run` (the JIT) the three versions behave like ordinary
objects. The difference appears in `raya compile exe`.

## What keeps a loop allocation-free

The compiler allocates a value only where it **escapes**: where it has to exist as an object.

| In the loop | Allocates? |
|---|---|
| Building values, passing them to small functions, returning them | No: split into registers |
| Calling a small function (up to 1,500 characters of source) that takes or returns a value | No: always inlined |
| Calling a large function that takes or returns a value | Yes, once per call, to cross it |
| Storing a value in a list, map or field of an ordinary object | Yes, at the store |
| Capturing a value in a closure | Yes |
| Passing it as `Object` or `dynamic` | Yes |
| Escaping only on a rare branch (an error path, the last iteration) | Only on that branch |

So:

- **Use a value class or a record** for small groups of numbers in hot code.
- **Keep escapes out of the loop.** Store the result once after the loop, not every iteration.
- **Keep helpers small**, or the value has to be built to cross the call.
- **Iterate typed data directly.** `for (final x in float64List)` and `float64List.forEach(...)` are
  rewritten to indexed loops with no iterator and no boxed `double`.
- **Fields of ordinary classes:** a value-class field inside an ordinary class is still a reference to a
  separate object in the 0.0.1 SDK. Storing it inline (and `StructList<C>`, contiguous storage for many
  values) is merged into `main` after 0.0.1 (patch SP-005).

## Measuring your own code

1. Compile with `raya compile exe`; JIT timings don't show this optimization.
2. Time the hot function with a `Stopwatch` over enough iterations to take at least a few hundred
   milliseconds, and run it more than once.
3. Compare against the same code compiled with the optimization off (below). If the times match, the
   loop is not allocation-bound, or a value escapes on every iteration.

## Turning it off

The flags go to the AOT compiler:

```sh
raya compile exe --extra-gen-snapshot-options=--no-raya-value-phi-splitting loop.ray -o loop_off
./loop_off
```

```text
ordinary class: 12525009.744938 in 539 ms
value class: 12525009.744938 in 445 ms
record: 12525009.744938 in 1391 ms
```

With splitting off, the value class and the record lose their advantage (the timings move around a lot
from run to run, because the loops are now dominated by allocation and garbage collection). The full list
of value flags is in [Experiments and VM flags](../tools/experiments.md#value-class-and-record-flags).

## See also

- [Value classes](../language/value-classes.md) and [Records as values](../language/records-as-values.md):
  the rules and the language side.
- [SIMD](simd.md): once the allocations are gone, SIMD instructions are the next step.
