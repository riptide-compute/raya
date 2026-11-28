# Raya documentation

Raya is a programming language, compiler and runtime from [Riptide](https://riptidecompute.com), built on
the Dart SDK. It keeps Dart's language, packages and tools, and adds value classes, data classes,
allocation-free loops, SIMD and matrix instructions on arm64, and exact-maths techniques, with every change
listed and tested.

Every runnable example in these pages was run on the Raya SDK (0.0.1, macOS on Apple silicon), and its
output is shown as it printed. `tool/raya_docs_check.sh` runs them all again and checks the output against
the page. Features merged after 0.0.1 are marked on their pages, and their examples are not runnable there.

**New to Raya?** Start with [Getting started](getting-started.md). **Know Dart?** Read
[Coming from Dart](coming-from-dart.md); it is short.

## Contents

### Start here

| Page | What it covers |
|---|---|
| [Getting started](getting-started.md) | Install, first program, a project, a package, tests, a native executable |
| [Coming from Dart](coming-from-dart.md) | What is the same, what changed, every renamed thing in one table |
| [FAQ](faq.md) | Is it Dart? Dart packages, platforms, production readiness, testing, licence, speed |

### Language

| Page | What it covers |
|---|---|
| [Language tour](language/index.md) | Every addition in one short example each |
| [Value classes](language/value-classes.md) | `@pragma('raya:value')`: small immutable types with no identity, kept in registers |
| [Records as values](language/records-as-values.md) | Records carried around loops without allocation |
| [Data classes](language/data-classes.md) | `data class`: `==`, `hashCode`, `toString`, `copyWith` and JSON from one line |
| [Shared data](language/shared-data.md) | `@pragma('vm:shared')` fields, `Mutex` and `ConditionVariable` across isolates |
| [Const functions](language/const-functions.md) | Functions the compiler runs to build constants (after 0.0.1) |
| [Exact maths](exact-maths.md) | Exact geometric tests with integers, and why floating point fails at boundaries |

### Performance

| Page | What it covers |
|---|---|
| [Making Raya code fast](performance/index.md) | Where time goes and which feature addresses it |
| [Allocation-free loops](performance/allocation-free-loops.md) | One loop three ways, measured, and how to keep loops allocation-free |
| [SIMD on arm64](performance/simd.md) | NEON instructions, `@pragma('raya:simd')` intrinsics, the auto-vectoriser |
| [Matrix maths](performance/matrix.md) | Matrix multiply on the CPU's matrix unit from Raya code |
| [Parallel compilation](performance/parallel-compilation.md) | Multi-threaded `raya compile exe`, measured, and when to turn it down |
| [Raya vs C and C++](../benchmarks.md) | Every benchmark, wins and losses, with confidence intervals |

### Tools

| Page | What it covers |
|---|---|
| [The `raya` command](tools/cli.md) | Every subcommand, with an example and its pitfalls |
| [Packages](tools/packages.md) | `raya add`, `raya get`, `raya pkg` (and `raya pub`); `pubspec.yaml`, sources, lockfiles, the cache |
| [Experiments and VM flags](tools/experiments.md) | Every experiment and Raya VM flag, where it goes, and its status |

### Reference

| Page | What it covers |
|---|---|
| [RAYA_PATCHES.md](../../RAYA_PATCHES.md) | Every change Raya makes to Dart, with its guarding test and status |
| [Contributing](../../CONTRIBUTING.md) | How to build Raya and send a change |

## Support Raya

Raya is open source and free to use. If it is useful to you, see
[riptidecompute.com/support](https://riptidecompute.com/support).
