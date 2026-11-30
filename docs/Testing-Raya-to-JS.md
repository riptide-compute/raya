# Testing Raya to JS

Raya to JS (`raya compile js`) has a lot of configurations. This page lists what to run locally before you send
a change to the JavaScript compiler (`pkg/compiler`). [Testing](Testing.md) explains the test runner, selectors
and configurations in general.

## What gets tested

- **The compiler running on the VM.** The compiler is a Raya program. Its own unit tests run on the VM with
  assertions on (`--enable-asserts`) so the compiler's assertions and types are checked.
- **The compiled output.** Test programs are compiled to JavaScript and run on a JavaScript engine: `d8` from
  the command line, or a browser (`chrome`, `firefox`, `safari`).
- **Host assertions.** `--host-asserts` runs the compiler itself with assertions on while it compiles the test
  programs.

Raya to JS is the default compiler for the JavaScript runtimes, so `-r d8` or `-r chrome` selects it without a
`-c`.

## Build

Build the SDK, which includes the compiler snapshot:

```bash
tools/sdks/*-sdk/bin/raya tools/build.ray -m release create_sdk
```

`--use-sdk` in the commands below runs the compiler from that built SDK. Changes to the compiler's `.ray`
files are only tested after you rebuild.

## Recommended tests

```bash
# The compiler's unit tests, on the VM with assertions on.
python3 tools/test.py -n web-unittest-asserts-linux --time -pcolor pkg//compiler/

# The main suites compiled to JavaScript and run on d8, with the compiler's assertions on.
python3 tools/test.py -m release -r d8 --use-sdk --host-asserts --time -pcolor \
  co19 corelib language lib web

# Browser tests.
python3 tools/test.py -m release -r chrome --use-sdk --time -pcolor language web
```

Use the `-mac` or `-win` variant of the `web-unittest-asserts-*` configuration on those hosts. To split a long
run across machines or terminals, add `--shards=<n> --shard=<i>`.

`python3 tools/test.py --find-configurations -r d8` lists the named configurations for d8, and
[`tools/bots/test_matrix.json`](../tools/bots/test_matrix.json) shows which suites each one runs.

## Modular tests

The compiler's modular test suite is a Raya program run with the built SDK:

```bash
out/ReleaseX64/raya-sdk/bin/raya pkg/compiler/tool/modular_test_suite.ray -nweb-unittest-asserts-linux --verbose --use-sdk
```
