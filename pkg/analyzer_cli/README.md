# SDK development code analysis

This package used to be the stand-alone command-line tool for statically
analyzing Raya code. That job is done by `raya analyze` (see
[the CLI reference](../../docs/raya/tools/cli.md#raya-analyze)), and this tool
is not published.

**Do not** depend on the command line interface or other semantics in
this directory: it is an internal tool for SDK development, used
as the `dart2analyzer` "compiler" for `tools/test.py` in the SDK.
It is configured as part of the test runner, in
[`pkg/test_runner/lib/src/compiler_configuration.ray`](../test_runner/lib/src/compiler_configuration.ray).

## SDK development usage

For SDK development, run analysis from the test tool to validate analysis
conclusions on language samples in the `tests/` directory.
From the root of the SDK:

```sh
python3 tools/test.py --build --use-sdk -c dart2analyzer co19 language
```

This builds the Raya VM and compiles the analyzer into a snapshot, then uses
that snapshot while analyzing those directories under `tests/`. Without
`--use-sdk`, test.py uses the source code version of the analyzer
instead of the compiled one, which can be useful for debugging. See
[Testing](../../docs/Testing.md) for more on the test runner.
