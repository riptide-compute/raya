# Raya documentation

**Using Raya?** Start at the [Raya documentation](raya/README.md): getting started, the language, performance,
exact maths, the `raya` tool and packages. Every runnable example there is checked against the language on every
change.

**Working on Raya itself?** This folder is the handbook for the compiler, runtime and tools.

## Build and test

- [Building the SDK](Building.md), and for [ARM or RISC-V](Building-Dart-SDK-for-ARM-or-RISC-V.md) and
  [Android](Building-the-Dart-VM-for-Android.md)
- [Testing](Testing.md), [testing the VM](Testing-the-VM.md) and [test requirements](Test-Requirements.md)
- [Benchmarks](benchmarks.md): Raya against C and C++, the wins and the losses, and how each was measured

## Changing the language and the runtime

- [Experimental flags](Experimental-Flags.md) and [language versions and experiments](process/language-versions-and-experiments.md)
- [Breaking change process](process/breaking-changes.md) and [changes behind experiment flags](process/experimental-flags.md)
- The compiler's intermediate form: [Kernel documentation](Kernel-Documentation.md),
  [type system](Kernel-Type-System.md), [operational semantics](Kernel-Operational-Semantics.md)

## Contributing

Every change to Raya is listed in [RAYA_PATCHES.md](../RAYA_PATCHES.md) with the test that guards it, and a change
without a guarding test isn't accepted. Contributions come as GitHub pull requests; see
[CONTRIBUTING](../CONTRIBUTING.md). Issues go to [GitHub Issues](https://github.com/riptide-compute/raya/issues).
