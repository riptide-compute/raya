# Raya CLI tooling

```
A command-line utility for Raya development.

Usage: raya <command|raya-file> [arguments]

Global options:
-v, --verbose               Show additional command output.
    --version               Print the Raya SDK version.
    --enable-analytics      Enable analytics.
    --disable-analytics     Disable analytics.
    --suppress-analytics    Disallow analytics for this `raya *` run without changing the analytics configuration.
-h, --help                  Print this usage information.

Available commands:

Global
  install     Install or upgrade a Raya CLI tool for global use.
  installed   List globally installed Raya CLI tools.
  uninstall   Remove a globally installed Raya CLI tool.

Project
  build       Build a Raya application including code assets.
  compile     Compile Raya to various formats.
  create      Create a new Raya project.
  hooks       Run build hooks on demand.
  pub         Work with packages.
  add         Add a dependency to pubspec.yaml (same as `raya pub add`).
  get         Get the current package's dependencies (same as `raya pub get`).
  pkg         Work with packages (same as `raya pub`).
  run         Run a Raya program from a file or a local or remote package.
  test        Run tests for a project.

Source code
  analyze     Analyze Raya code in a directory.
  fix         Apply automated fixes to Raya source code.
  format      Idiomatically format Raya source code.

Tools
  devtools    Open DevTools (optionally connecting to an existing application).
  info        Show diagnostic information about the installed tooling.

Run "raya help <command>" for more information about a command.
See https://github.com/riptide-compute/raya/blob/main/docs/raya/tools/cli.md for detailed documentation.
```

## Contributing

If you'd like to contribute to the Raya CLI tool, please start by reading the
[contribution guidelines][contributing] for the Dart project. Then familiarize
yourself with the [design principles][design] that guide this tool's UX.

## Features and bugs

Please file feature requests and bugs in the Dart SDK [issue tracker][tracker]
with label `area-dart-cli`.

[contributing]: https://github.com/dart-lang/sdk/blob/main/CONTRIBUTING.md
[design]: https://github.com/dart-lang/sdk/blob/main/pkg/dartdev/doc/design.md
[tracker]: https://github.com/dart-lang/sdk/labels/area-dart-cli
