# Packages

The compiler, analyzer, formatter, `raya` tool, VM service and the rest of Raya's toolchain, one package per
folder. The SDK build compiles them into the tools in `bin/`; they are not published separately.

`pubspec.yaml` at the repository root makes `pkg/` one workspace, so every package resolves against the same
versions. After adding a package, list it there and run `tools/generate_package_config.ray`.

Run a package's tests with `tools/test.py` (for example `./tools/test.py -m release pkg/dartdev`); `raya test`
isn't used inside the SDK repository.
