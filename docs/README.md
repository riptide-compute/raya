# Raya documentation

**Using Raya?** Start at the [Raya documentation](raya/README.md): getting started, the language, performance,
exact maths, the `raya` tool and packages. Every runnable example there is checked against the language on every
change.

**Working on Raya itself?** This folder is the handbook for the compiler, runtime and tools.

## Build and test

- [Building the SDK](Building.md), and for [ARM or RISC-V](Building-for-ARM-or-RISC-V.md) and
  [Android](Building-the-VM-for-Android.md)
- [Testing](Testing.md) (the test runner, test formats and the gate), [testing the VM](Testing-the-VM.md),
  [testing Raya to JS](Testing-Raya-to-JS.md), [status files](Status-files.md) and
  [test requirements](Test-Requirements.md)
- [Debugging the VM with AddressSanitizer](Debugging-the-VM-with-AddressSanitizer.md) and the other sanitizers
- [Benchmarks](benchmarks.md): Raya against C and C++, the wins and the losses, and how each was measured

## Changing the language and the runtime

- [Experimental flags](Experimental-Flags.md) and [language versions and experiments](process/language-versions-and-experiments.md)
- [Changes behind experiment flags](process/experimental-flags.md)
- The compiler's intermediate form: [Kernel documentation](Kernel-Documentation.md),
  [type system](Kernel-Type-System.md), [operational semantics](Kernel-Operational-Semantics.md) and
  [developer notes](Kernel-developer-notes.md)
- The VM: [frequently asked questions](VM-FAQ.md) (inlining) and
  [setting VM flags in standalone executables](Settings-VM-flags-in-standalone-executables.md)

## Contributing

Every change to Raya is listed in [RAYA_PATCHES.md](../RAYA_PATCHES.md) with the test that guards it, and a change
without a guarding test isn't accepted. Contributions come as GitHub pull requests; see
[CONTRIBUTING](../CONTRIBUTING.md). Issues go to [GitHub Issues](https://github.com/riptide-compute/raya/issues).
