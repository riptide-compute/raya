# Const functions

> **Status:** merged into `main` after the 0.0.1 SDK was built (patch SP-030 in
> [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)), behind the experiment `raya-const-functions`. **It is not
> in the 0.0.1 SDK**: there, `--enable-experiment=raya-const-functions` prints
> `Unknown experiment: raya-const-functions`. So every example on this page is a fragment taken from the
> patch's tests, not a sample run against a released SDK, and the outputs shown are what those tests
> check. One part is still on a branch: the analyzer reports errors in const functions, but working out
> their values in the IDE (hover, "make this function const" fixes) is on `raya/const-fn-analyzer-eval`.

A const function is an ordinary function marked `const`. When a constant expression calls it, the
compiler runs it and puts the result in your program as a constant. At run time there is nothing left to
compute.

- [Why](#why)
- [Write one](#write-one)
- [Where you can call it](#where-you-can-call-it)
- [What a const function may do](#what-a-const-function-may-do)
- [Limits](#limits)
- [Errors](#errors)
- [Turn it on](#turn-it-on)
- [How it compares](#how-it-compares)

## Why

Programs are full of values that never change but are tedious to write by hand: a CRC table, a table of
sines in fixed point, the bit patterns for an instruction set, a lookup from names to codes. Without const
functions you have three choices, and each costs something:

- **Compute at startup** in a `final` field. Every run pays for it, and the value can't be used where the
  language needs a constant (a `switch` case, a default parameter value, an annotation, a `const` constructor).
- **Paste the numbers** into the source. Correct only as long as nobody changes the formula.
- **Generate a file** with a script or `build_runner`. Another tool, another file to keep in step.

A const function keeps the formula in your source as ordinary Raya code, and the compiler turns it into
the table.

## Write one

Put `const` before the return type. This is a CRC-32 table, 256 entries of 8 steps each, from the
patch's test:

```raya-fragment
const List<int> crcTable() {
  final table = List<int>.filled(256, 0);
  for (var n = 0; n < 256; n++) {
    var c = n;
    for (var k = 0; k < 8; k++) {
      c = (c & 1) != 0 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
    }
    table[n] = c;
  }
  return table;
}

const List<int> crc = crcTable(); // computed by the compiler

int crc32(List<int> bytes) {
  var c = 0xFFFFFFFF;
  for (final b in bytes) {
    c = crc[(c ^ b) & 0xFF] ^ (c >>> 8);
  }
  return c ^ 0xFFFFFFFF;
}

void main() {
  print(crc32('123456789'.codeUnits).toRadixString(16)); // cbf43926, the standard check value
}
```

Inside the function you write normal code: local variables, loops, a mutable list. The list is scratch
space while the function runs; what comes out is a constant list, and calling `crcTable()` twice in
constant expressions gives the same canonical object.

A const function is still a function. Called outside a constant expression (`crcTable()` in `main`), it
runs at run time like any other and returns the same values.

## Where you can call it

A call is a constant wherever the language needs a constant, as long as its arguments are constants:

```raya-fragment
const int square(int x) => x * x;

const int clamp(int x, {int lo = 0, int hi = 100}) =>
    x < lo ? lo : (x > hi ? hi : x);

const List<int> get squares => [for (var i = 0; i < 4; i++) square(i)];

class Table {
  static const int width() => 8;
}

const int nine = square(3);                         // a constant
const List<int> listed = [square(1), ...squares];   // inside a collection literal
const String text = 'n=${square(2)}';               // in string interpolation

int describe(int n, [int extra = square(2)]) => n + extra;  // a default value

String classify(int n) => switch (n) {
  nine => 'nine',                                   // a switch case
  _ => 'other',
};
```

`const` is allowed on top-level functions and getters, static methods and getters (in classes, mixins,
enums, extensions and extension types) and local functions inside a const function. It is not allowed on
instance methods, setters, operators, `external` functions, or `async`, `async*` and `sync*` functions.

## What a const function may do

Allowed:

- local variables, `if`, `for`, `for`-in, `while`, `do`, `switch`, `try`, `break`, `continue`, labels and
  recursion;
- calls to other const functions and `const` constructors;
- constant top-level and static variables;
- scratch collections: list, map and set literals, `List.filled`, `List.generate`, `Map.of`, `Set.from`
  and similar, `StringBuffer`, and typed data and `BigInt`; they become constants when they are returned;
- the core library members on a fixed allowlist (arithmetic, `String`, `List`, `Map` and `Set` methods
  that compute rather than observe the outside world);
- closures, as long as they don't leave the function.

Not allowed, each with a compile-time error at the offending token:

- non-const top-level or static variables, read or written;
- calls to functions and constructors that aren't const;
- instance members outside the allowlist, and dynamic calls;
- anything whose value isn't known at compile time: `DateTime.now`, `Random`, `Stopwatch`,
  `identityHashCode`, `raya:io`, `raya:ffi`, `raya:isolate`;
- `late` locals, `async` code, generators.

Only constant values can leave: returning a `StringBuffer` or a closure is an error.

## Limits

The compiler must finish, so evaluation has a budget. A loop that never ends is an error at the
constant, never a hang:

```raya-fragment
const int spin() {
  var i = 0;
  while (true) {
    i++;
  }
}

const int forever = spin();
```

```text
Constant evaluation error:
While evaluating the call to 'spin'.
Evaluating 'forever' took more than 10,000,000 steps.
This loop was running when the limit was reached.
```

| Limit | Value |
|---|---|
| Steps per constant | 10,000,000 (every element or character an operation creates, copies or scans counts, so one call can't allocate more than the budget allows) |
| Call depth | 1,000 nested calls |
| Nesting of the resulting constant | 256 levels |

## Errors

The front end and the analyzer report the same message at the same token. Calling a function that isn't
const:

```raya-fragment
int plain(int x) => x;

const int bad() => plain(1);
```

```text
A const function can only call const functions, but 'plain' isn't const.
Try making 'plain' const.
```

Using a variable that isn't const:

```raya-fragment
int counter = 0;

const int readsVariables() => counter;
```

```text
A const function can't use the non-const variable 'counter'.
```

## Turn it on

On an SDK built from `main` (not 0.0.1), pass the experiment to every command that compiles or analyzes:

```sh
raya run --enable-experiment=raya-const-functions bin/main.ray
```

```yaml
# analysis_options.yaml
analyzer:
  enable-experiment:
    - raya-const-functions
```

An older, unfinished experiment called `const-functions` also exists in the compiler. Raya's is separate and
that one stays off.

## How it compares

- **C++ `constexpr` and Zig `comptime`** are the closest relatives: ordinary code the compiler runs.
  Raya's version is opt-in per function, checked when you write the function (not only when a call is
  evaluated), and limited by a step budget instead of a recursion depth alone.
- **Code generators** (`build_runner`) can do anything, including reading files. Const functions can't
  read files or the clock, which is what makes their results reproducible.
- **`final` fields computed at startup** remain the right tool when the value depends on the machine or
  the input.

## See also

- [Experiments and VM flags](../tools/experiments.md#language-experiments)
- [Data classes](data-classes.md): `data class const` gives a data class a `const` constructor, so const
  functions can build and return them.
