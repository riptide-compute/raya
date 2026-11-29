# Frequently asked questions

- [Is Raya Dart?](#is-raya-dart)
- [Can I use Dart packages?](#can-i-use-dart-packages)
- [Which platforms does it run on?](#which-platforms-does-it-run-on)
- [Is it ready for production?](#is-it-ready-for-production)
- [How is it tested?](#how-is-it-tested)
- [What is the licence?](#what-is-the-licence)
- [How fast is it compared with C?](#how-fast-is-it-compared-with-c)
- [Why `raya add` and `raya pub add`?](#why-raya-add-and-raya-pub-add)
- [Will my Raya code run on stock Dart?](#will-my-raya-code-run-on-stock-dart)
- [How do I support Raya?](#how-do-i-support-raya)

## Is Raya Dart?

Raya is Riptide's own language, compiler and runtime. It grew from Dart 3.13.7, so Dart code, pub packages and
the familiar tools work from day one, and everything past that (value classes, exact maths, SIMD, the matrix unit,
LLVM for numeric loops, code push) is Raya's. Raya is made by [Riptide](https://riptidecompute.com) and is not
affiliated with or endorsed by Google or the Dart team.

The language is Dart 3.13's language, with additions behind experiment flags. The differences you meet
first are names: source files end in `.ray`, core libraries are `raya:core`, `raya:math` and so on, and the
command is `raya`. [Coming from Dart](coming-from-dart.md) lists every difference. What Raya adds is
mostly in the compiler and runtime: value classes, allocation-free records, SIMD instructions and matrix
kernels on arm64, bounds-check removal, parallel AOT compilation. [RAYA_PATCHES.md](../../RAYA_PATCHES.md)
lists every change.

## Can I use Dart packages?

Yes. Packages come from [pub.dev](https://pub.dev), the registry Dart uses, and Raya converts each one to
Raya names as it downloads it (`dart:` imports become `raya:`, `.dart` files become `.ray`). Pure Dart
packages work without changes:

```sh
raya add characters        # or: raya pub add characters
```

Git and path dependencies are not converted; they must already be in Raya form.
[Packages](tools/packages.md) has the details.

## Which platforms does it run on?

Builds exist today for **macOS on Apple silicon**. Linux (x64 and arm64) and Windows (x64) builds are
next. Several optimizations are arm64-specific (SIMD instructions, the matrix unit); on other CPUs the
same source runs with Dart's portable code paths, so programs give the same results everywhere.

## Is it ready for production?

Not yet. The version is 0.x: language additions are behind experiment flags and may change, and there
are known gaps, listed on each feature's page. The base is a released, stable Dart, and Raya's rule is
that every change passes Dart's own test suites plus its own guarding tests, but Raya itself is young. Use
it where you can test what you ship.

## How is it tested?

Every change Raya makes on top of Dart has a guarding test, a test that fails if the change breaks.
[RAYA_PATCHES.md](../../RAYA_PATCHES.md) lists each change with its test and its status. A change without a
guarding test is not accepted.

Changes reach `main` through a gate that builds the SDK and runs the patch guards, the VM tests in JIT and
AOT, the language and standalone (I/O and runtime) tests in AOT, and the VM tests under AddressSanitizer and
ThreadSanitizer. Every test Raya keeps passes; there is no list of known failures. Tests that cover
something Raya doesn't ship (Windows-only tests, for now) are removed, each with its reason in
RAYA_PATCHES.md. Every runnable example in these docs is run by `tool/raya_docs_check.sh` against a real
SDK, and its output is checked against the page.

## What is the licence?

BSD 3-Clause, the same licence as the Dart SDK it is built from. See [LICENSE](../../LICENSE); the upstream
licence and its authors are kept, unchanged, in [licenses/](../../licenses/).

## How fast is it compared with C?

It depends on the program, and we publish both sides. [Raya vs C and C++](../benchmarks.md) has every
benchmark we ran, with how it was measured. Raya wins some (binary-trees, spectral-norm, its matrix
kernels against vectorized C loops, exact int8 matrix multiply that Apple's Accelerate doesn't offer) and
loses others (n-body, mandelbrot, string building, hash maps against a hand-written C table, start-up
time, executable size). [Making Raya code fast](performance/index.md) explains which feature to use for
which kind of code.

## Why `raya add` and `raya pub add`?

They are the same command. `raya add`, `raya get` and `raya pkg …` are short names for `raya pub add`,
`raya pub get` and `raya pub …`. The `pub` spelling stays so that Dart and Flutter tutorials, scripts and
habits carry over unchanged. The short names are newer than the 0.0.1 SDK; on 0.0.1 use `raya pub`.

## Will my Raya code run on stock Dart?

Mostly, once the names are mapped back (`raya:` to `dart:`, `.ray` to `.dart`). Pragmas such as
`@pragma('raya:value')` are ignored by Dart, so the code runs, without Raya's optimizations. Code that
uses an experiment (`data class`, const functions) needs Raya. One thing to watch: a value class that
declares neither `==` nor `hashCode` gets both generated in Raya but has identity equality in Dart, so
declare them yourself if you compile the same code with both.

## How do I support Raya?

Use it, report what breaks, and see [riptidecompute.com/support](https://riptidecompute.com/support) for
sponsorship.
