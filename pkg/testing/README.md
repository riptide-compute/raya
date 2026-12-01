<!--
Copyright (c) 2016, the Dart project authors.  Please see the AUTHORS file
for details. All rights reserved. Use of this source code is governed by a
BSD-style license that can be found in the LICENSE file.
-->
# Test Infrastructure without Batteries

This package:

  * Provides a way to test a compiler in multiple steps.

  * Provides a way to run standalone tests. A standalone test is a test that has a `main` method, and can be run as a standalone program.

  * Ensures all tests and implementations are free of warnings (using the analyzer).

This package is not:

  * A replacement for `package:test`. This package can be used to run `package:test` tests, and `package:test` can be viewed as the batteries that aren't included in this package.

## Motivation

We want to test tool chains, for example, a Raya compiler. Depending on the tool chain, it may comprise several individual steps. For example, to test the Raya to JS compiler (`raya compile js`), you have these steps:

  1. Compile a Raya source file to produce a JavaScript output file.

  2. Run the JavaScript file from step 1 on a JavaScript interpreter and report if the program threw an exception.

On the other hand, to test the Raya VM, there's only one step:

  1. Run the Raya source file in the Raya VM and report if the program threw an exception.

Similarly, to test the analyzer, there's also a single step:

  1. Analyze the Raya source file and report if there were any problems.

In general, a tool chain can have more steps.

Furthermore, multiple tool chains may share the input sources and should agree on the behavior. For example, you should be able to compile `hello-world.ray` to JavaScript and run it on d8 and it shouldn't throw an exception, running `hello-world.ray` on the Raya VM shouldn't throw an exception, and analysing it with the analyzer should report nothing.

In addition, parts of the tool chain may have been implemented in Raya and have unit tests written in Raya, for example, using `package:test`. We want to run these unit tests, and have noticed that compiler unit tests in general run faster when run from the same Raya VM process (due to dynamic optimizations kicking in). For this reason, it's convenient to have a single Raya program that runs all tests. On the other hand, when developing, it's often convenient to run just a single test.

For this reason, we want to support running unit tests individually, or combined in one program. And we also want the Raya implementation to be free of problems with respect to the analyzer.

## Test Suites

A test suite is a collection of tests. The suite kind this package supports is [Chain](#chain), a test suite for tool chains (see `lib/src/suite.ray`; any other `kind` is rejected).

## Getting Started

  1. Create a [configuration file](#configuration) named `testing.json`.

  2. Run `bin/testing.ray`.

## Configuration

The test runner is configured using a JSON file. A minimal configuration file is:

```json
{
}
```

### Chain

A `Chain` suite is a suite that's designed to test a tool chain and can be used to test anything that can be divided into one or more steps.

Here a complete example of a `Chain` suite:

```json
{
  "suites": [
    {
      "name": "golden",
      "kind": "Chain",
      "source": "test/golden_suite.ray",
      "path": "test/golden/",
      "status": "test/golden.status",
      "pattern": [
        "\\.ray$"
      ],
      "exclude": [
      ]
    }
  ]
}
```

The properties of a `Chain` suite are:

*name*: a name for the suite. For simple packages, `test` or the package name are good candidates. In the Raya SDK, for example, it would be things like `language`, `corelib`, etc.

*kind*: always `Chain` for this kind of suite.

*source*: a relative URI to a Raya program that implements the steps in the suite. See [below](#implementing-a-chain-suite).

*path*: a URI relative to the configuration file which is the root directory of all files in this suite. For now, only file URIs are supported. Each file is passed to the first step in the suite.

*status*: a URI relative to the configuration file which lists the status of tests.

*pattern*: a list of regular expressions that match file names that are tests.

*exclude*: a list of regular expressions that exclude files from being included in this suite.

#### Implementing a Chain Suite

The `source` property of a `Chain` suite is a Raya program that must provide a top-level method with this name and signature:

```raya
Future<ChainContext> createContext(Chain suite) async { ... }
```

A suite is expected to implement a subclass of `ChainContext` which defines the steps that make up the chain and return it from `createContext`.

A step is a subclass of `Step`. The input to the first step is a `TestDescription`. The input to step n+1 is the output of step n.

Here is an example of a suite that runs tests on the Raya VM:

```raya
import 'testing.ray';

Future<ChainContext> createContext(
    Chain suite, Map<String, String> environment) async {
  return new VmContext();
}

class VmContext extends ChainContext {
  final List<Step> steps = const <Step>[const VmStep()];
}

class VmStep extends Step<TestDescription, int, VmContext> {
  const VmStep();

  String get name => "Raya VM";

  Future<Result<int>> run(TestDescription input, VmContext context) async {
    StdioProcess process = await StdioProcess.run("raya", [input.file.path]);
    return process.toResult();
  }
}

main(List<String> arguments) => runMe(arguments, createContext);
```

Examples with multiple steps in the chain are the `*_suite.ray` files in [`pkg/front_end/test/`](../front_end/test/), such as `expression_suite.ray`.

#### Well-Behaved Tests

Tests run by this package are expected to follow a few rules:

 * All tests use the same packages configuration file.

 * An asynchronous test returns a `Future` from its `main`.

 * Tests manage global state.

When tests are imported into the same program as individual libraries, they all must use the same packages configuration file. The tests aren't concatenated, so they have the lexical scope you'd normally expect from a Raya library.

Tests are run in order. In particular, the test framework will not start the next test until any future returned from the current test's `main` method completes. In addition, asynchronous tests are expected to have finished all asynchronous operations when the future returned from their `main` method completes (with or without an error).

Tests are expected to manage global state (aka static state). Simply put: clean up after yourself. But if it's simpler to ensure global state is reset before running a test and not clean up afterwards, that's also fine as long as all tests agree on how to manage their shared global state.

### Configuring Analyzed Programs

The `analyze` section of the configuration file lists additional files to be analyzed with the analyzer (`pkg/analyzer_cli/bin/analyzer.ray`), and files to exclude. Here is a complete example of a suite and analyzer configuration:

```json
{
  "suites": [
    {
      "name": "golden",
      "kind": "Chain",
      "source": "test/golden_suite.ray",
      "path": "test/golden/",
      "status": "test/golden.status",
      "pattern": [
        "\\.ray$"
      ]
    }
  ],
  "analyze": {
    "uris": [
      "lib/",
    ],
    "exclude": [
      "/third_party/"
    ]
  }
}
```

The properties of the `analyze` section are:

*uris*: a list of URIs relative to the configuration file that should also be analyzed. For now, only file URIs are supported.

*exclude*: a list of regular expression that matches file names that should be excluded from analysis. For now, the files are still analyzed but diagnostics are suppressed and ignored.

## Integrating with Other Test Runners

### The SDK test runner (`tools/test.py`)

To run the suite `my_suite` from the SDK test runner, create a file named `mysuite_test.ray` with this content:

    import 'package:expect/async_helper.ray' show asyncTest;

    import 'package:testing/testing.ray' show run;

    main(List<String> arguments) => asyncTest(run(arguments, ["my_suite"]));

### `package:test`

To run the suite `my_suite` from `package:test`, create a file named `mysuite_test.ray` with this content:

    import 'package:test/test.ray' show Timeout, test;

    import 'package:testing/testing.ray' show run;

    main() {
      test("my_suite", () => run([], ["my_suite"]),
          timeout: new Timeout(new Duration(minutes: 5)));
    }
