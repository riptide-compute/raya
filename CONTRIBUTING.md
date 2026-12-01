# Contributing to Raya

Thanks for helping. Raya moves fast, and one rule keeps it honest: **every change ships with the test that guards
it**, and `main` only moves when every test passes.

By taking part you agree to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Before you start

- **Bugs:** open a [bug report](https://github.com/riptide-compute/raya/issues/new/choose) with the smallest `.ray`
  program that shows it, what you expected, what happened, and `raya --version`.
- **Features:** open a feature request first. Raya is opinionated (exact maths, values in registers, SIMD, the matrix
  unit), so a short design discussion saves you a rejected pull request.
- **Performance:** open a performance issue with the program, the numbers and the machine. See
  [docs/benchmarks.md](docs/benchmarks.md) for how we measure.
- **Docs:** pull requests to `docs/raya` are always welcome. Every runnable sample must pass `tool/raya_docs_check.sh`.
- **Security problems:** never in a public issue. See [SECURITY.md](SECURITY.md).

## Making a change

1. Fork the repository and create a branch from `main`.
2. Build Raya: `tool/raya_build.sh` (see "Build from source" in the [README](README.md) and
   [docs/Building.md](docs/Building.md) for each platform's toolchain).
3. Make the change, and add or extend the test that guards it (`tests/language/raya_*`, the VM's `raya_*` tests
   under `runtime/tests/vm/`, or a `pkg/*/test` file).
4. If the change is a new Raya patch, add a row to [RAYA_PATCHES.md](RAYA_PATCHES.md): what it does, the files it
   touches, and its guarding test. Every commit of a patch starts with its id (`SP-031: ...`).
5. Run the checks:
   - `RAYA_TAG=0 tool/raya_gate.sh <release-tag>` runs every guarding test against a fresh build (see
     [Testing](docs/Testing.md#gate); it runs on an Apple silicon Mac).
   - `tool/raya_docs_check.sh <path-to-raya>` runs every sample in `docs/raya` if you changed docs or behaviour
     they show.
   - `python3 tool/raya_repo_check.py` runs the fast repository checks (links, branding, no assistant files).
6. Open a pull request against `main`. Fill in the template: what changed and why, and how you tested it.

A maintainer reviews every pull request, and the gate must pass before a change lands. Raya doesn't use GitHub
Actions: maintainers run the gate and the release builds on Riptide's own machines.

## Code style

Raya code follows the formatter: `raya format .`. C++ in `runtime/` follows the existing style (`.clang-format`).
Commit messages say what changed and why in the first line, in the imperative ("Fix …", "Add …").

## Licence

By contributing, you agree your contribution is licensed under the repository's [LICENSE](LICENSE) (BSD 3-Clause).
