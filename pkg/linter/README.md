# Linter for Raya

The linter package defines lint rules that identify and report on "lints" found in Raya code.  Linting is performed by the Raya
analysis server and the [`raya analyze`][analyze] command.

## Installing

The linter is bundled with the Raya SDK (see [Getting started](../../docs/raya/getting-started.md)); if you have an
up-to-date Raya SDK already, you're done!

## Usage

The linter gives you feedback to help you catch potential errors and keep your code consistent. Enforceable lint
rules (or "lints") are defined in [`lib/src/rules/`](lib/src/rules/) and described in [`messages.yaml`](messages.yaml),
and are configured via an `analysis_options.yaml` file. The linter is run from within the `raya analyze` command
shipped with the Raya SDK.  Assuming you have lints configured in an `analysis_options.yaml` file at the root of your
project with these contents:

```yaml
linter:
  rules:
    - annotate_overrides
    - hash_and_equals
    - prefer_is_not_empty
```
you could lint your package like this:

    $ raya analyze .

and see any violations of the `annotate_overrides`, `hash_and_equals`, and `prefer_is_not_empty` rules in the console.
A recommended set of lints is collected in `package:lints`.

If a specific lint warning should be ignored, it can be flagged with a comment.  For example,

```raya
   // ignore: camel_case_types
   class whyOhWhy { }
```

tells the Raya analyzer to ignore this instance of the `camel_case_types` warning.

End-of-line comments are supported as well.  The following communicates the same thing:

```raya
   class whyOhWhy { // ignore: camel_case_types
```

To ignore a rule for an entire file, use the `ignore_for_file` comment flag.  For example,

```raya
// ignore_for_file: camel_case_types

...

class whyOhWhy { }
```

tells the Raya analyzer to ignore all occurrences of the `camel_case_types` warning in this file.

As lints are treated the same as errors and warnings by the analyzer, their severity can similarly be configured in an options file.  For
example, an analysis options file that specifies

```yaml
linter:
  rules:
    - camel_case_types
analyzer:
  errors:
    camel_case_types: error
```

tells the analyzer to treat `camel_case_types` lints as errors.  For more on configuring analysis see the
[analyzer package](../analyzer/README.md#configuring-the-analyzer).

## Contributing

Feedback is greatly appreciated and contributions are welcome! Please read the
[contribution guidelines](CONTRIBUTING.md); mechanics of writing lints are covered [here](doc/writing-lints.md).

## Features and bugs

Feature requests, bug reports and fixes go through GitHub pull requests on riptide-compute/raya; see
[CONTRIBUTING.md](../../CONTRIBUTING.md).

[analyze]: ../../docs/raya/tools/cli.md#raya-analyze
