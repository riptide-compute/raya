# Contributing to Raya

Thanks for helping. Raya moves fast, and one rule keeps it honest: **every change ships with the test that guards
it**, and `main` only moves when every test passes.

## Before you start

- **Bugs:** open an issue with the smallest `.ray` program that shows it, what you expected, what happened, and
  `raya --version`.
- **Features:** open an issue first. Raya is opinionated (exact maths, values in registers, SIMD, the matrix unit), so
  a short design discussion saves you a rejected pull request.
- **Docs:** pull requests to `docs/raya` are always welcome. Every runnable sample must pass `tool/raya_docs_check.sh`.

## Making a change

1. Build Raya: see "Build from source" in the [README](README.md).
2. Make the change, and add or extend the test that guards it (`tests/language/raya_*`, `runtime/tests/vm/dart/raya_*`,
   or a `pkg/*/test` file).
3. If the change is a new Raya patch, add a row to [RAYA_PATCHES.md](RAYA_PATCHES.md): what it does, the files it
   touches, and its guarding test.
4. Run `tool/raya_gate.sh` (every guarding test) and `tool/raya_docs_check.sh`.
5. Open a pull request that says what changed and why, and how you tested it.

## Code style

Raya code follows the formatter: `raya format .`. C++ in `runtime/` follows the existing style (`.clang-format`).

## Licence

By contributing, you agree your contribution is licensed under the repository's [LICENSE](LICENSE) (BSD 3-clause).

Dart's original contributing guide is kept as [CONTRIBUTING.dart-sdk.md](CONTRIBUTING.dart-sdk.md); issues that are in
upstream Dart and not in Raya belong at https://github.com/dart-lang/sdk.
