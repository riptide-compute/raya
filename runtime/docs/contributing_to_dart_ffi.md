# Contributing to the Raya FFI

First, go through the [general contributions guide](../../CONTRIBUTING.md).


# Raya FFI architecture

The Raya FFI is implemented in four main locations:

1. the `raya:ffi` library files,
2. the analyzer,
3. the CFE (common front end), and
4. the VM (virtual machine).

The `raya:ffi` library files contain the public API for `raya:ffi`.
The analyzer checks that Raya code using `raya:ffi` does not contain any errors when opening an IDE or using `raya analyze`.
The CFE performs similar checks, but does so when running Raya code with `raya run` or compiling Raya code with `raya compile`.
If there are no errors, the CFE “transforms” or “desugars” most `raya:ffi` code into lower level concepts.
These are encoded in the kernel file.
The VM (or precompiler) takes the kernel file and compiles it into machine code.

```
     ╭─────────────╮
     │╭─────────────╮       ╔══════════╗
     ││╭─────────────╮┣━━━▶ ║ Analyzer ║ ┣━━━▶  Error messages
     ┆││ Raya Source │      ╚══════════╝
     ┆┆│             │
      ┆┆             ┆
       ┆             ┆

     ╭─────────────╮
     │╭─────────────╮       ╔═════╗
     ││╭─────────────╮┣━━━▶ ║ CFE ║ ┣━━━▶  Error messages
     ┆││ Raya Source │      ╚═════╝
     ┆┆│             │
      ┆┆             ┆
       ┆             ┆

     ╭─────────────╮                       ╭────────────╮
     │╭─────────────╮       ╔═════╗        │╭────────────╮        ╔════╗
     ││╭─────────────╮┣━━━▶ ║ CFE ║ ┣━━━▶  ││╭────────────╮ ┣━━━▶ ║ VM ║
     ┆││ Raya Source │      ╚═════╝        │││ Kernel AST │       ╚════╝
     ┆┆│             │                     ╰││ (binary)   │
      ┆┆             ┆                      ╰│            │
       ┆             ┆                       ╰────────────╯
```

The analyzer and CFE are implemented in Raya code.
The VM is implemented in C++. The analyzer and CFE are relatively easy to work on.
Working on the VM is more complicated.
So let’s focus on the analyzer and CFE first.

Most bugs/features require contributing to various parts of the implementation in the FFI.
But some bugs might be localized to for example only the analyzer.


# Contributing to the Raya FFI library files

The public API and some of the implementation is ordinary Raya code.


## Implementation files

- `sdk/lib/ffi/(.*).ray` contains the public API, it hides implementation details.
- `sdk/lib/_internal/vm/lib/ffi(.*)_patch.ray` contains the implementation details hidden from the public API.

However, many of the functions are either marked `external` or their implementation throws.
The real implementation of these functions is in the VM.


# Contributing to the Raya FFI analyzer implementation

## Documentation

Familiarize yourself with the architecture of the analyzer by reading the documentation on the [AST (abstract syntax tree)](../../pkg/analyzer/doc/tutorial/ast.md) and [element model](../../pkg/analyzer/doc/tutorial/element.md).


## Implementation files

- `pkg/analyzer/lib/src/generated/ffi_verifier.ray`. The whole implementation of the FFI in the analyzer is in this file.


## Test files

Unit tests

- `pkg/analyzer/test/src/diagnostics/ffi_(.*)_test.ray`. Run with `$ raya pkg/analyzer/test/src/diagnostics/ffi_native_test.ray`. These unit tests don’t require rebuilding the SDK.
- These unit tests are run against a mock SDK: `pkg/analyzer/lib/src/test_utilities/mock_sdk.ray`.

Integration tests

- `tests/ffi/static_checks/(.*)_test.ray`. Prefer creating new tests with the “new style” `// [analyzer] ...`. The tests can be run with `$ tools/build.py -mrelease runtime create_platform_sdk && tools/test.py -cfasta -c<analyzer> -mrelease tests/ffi/static_checks/vmspecific_static_checks_array_test.ray`, where `<analyzer>` is the analyzer configuration listed in [Testing](../../docs/Testing.md#configurations). These tests require rebuilding the SDK. These tests also can contain `// [cfe] ...` error expectations. Which makes them good for checking that the behavior is similar in the CFE and analyzer implementation. And because these test files are standalone Raya programs, you can easily pass them as an argument to the analyzer when running from source in the debugger.


## Running in the debugger

If you’re using VS Code, you can use the following configuration to run the analyzer from source and be able to set breakpoints. The `type` value is the debug adapter id of the language extension, so keep it as written.

```
      {
        "name": "raya analyzer.ray",
        "type": "dart",
        "request": "launch",
        "program": "pkg/analyzer_cli/bin/analyzer.ray",
        "args": [
          "tests/ffi/static_checks/vmspecific_static_checks_array_test.ray",
        ],
        "toolArgs": [],
        "enableAsserts": true,
        "cwd": "${workspaceFolder}",
      },
```

Replace the file under test in args as needed.

To run the unit tests in the debugger:

```
      {
        "name": "raya pkg/analyzer/test/...",
        "type": "dart",
        "request": "launch",
        "program": "pkg/analyzer/test/src/diagnostics/subtype_of_struct_class_test.ray",
        "args": [],
        "enableAsserts": true,
        "cwd": "${workspaceFolder}",
      },
```

Replace the test as needed.

## Gotcha’s

- Methods must be alphabetically sorted. Run `$ raya pkg/analysis_server/test/verify_sorted_test.ray`.


## Learning from earlier changes

You can learn a lot from looking at previous changes:

- The git history of the verifier: `$ git log -- pkg/analyzer/lib/src/generated/ffi_verifier.ray`.


# Contributing to the Raya FFI CFE implementation

## Implementation files

- `pkg/vm/lib/modular/transformations/ffi/(.*).ray` contains the CFE transformations for `raya:ffi`.


## Test files

- `pkg/vm/testcases/transformations/ffi/(.*).ray` are the input files and the `.expect` files are a human readable version of kernel files. The tests can be run and their expect files updated with `$ tools/build.py -ax64 -mrelease create_platform_sdk runtime && raya -DupdateExpectations=true pkg/vm/test/transformations/ffi_test.ray`.


## Running in the debugger

Running the transformation tests from source in the debugger can be done with the following configuration.

```
      {
        "name": "raya pkg/vm/test/transformations/ffi_test.ray",
        "type": "dart",
        "request": "launch",
        "program": "pkg/vm/test/transformations/ffi_test.ray",
        "args": [
          "compound_copies",
        ],
        "toolArgs": [
          "-DupdateExpectations=true",
        ],
        "enableAsserts": true,
        "cwd": "${workspaceFolder}",
      },
```

Running the CFE on a Raya file can be done with the following configuration.

```
      {
        "name": "raya gen_kernel.ray",
        "type": "dart",
        "request": "launch",
        "program": "pkg/vm/bin/gen_kernel.ray",
        "args": [
          "--platform=${workspaceFolder}/xcodebuild/ReleaseARM64/vm_platform.dill",
          "third_party/pkg/native/pkgs/ffi/test/allocation_test.ray",
        ],
        "toolArgs": [],
        "enableAsserts": true,
        "cwd": "${workspaceFolder}",
      },
```

You can read more about kernel format in the [VM readme](README.md).


# Contributing to the Raya FFI implementation in the VM

In order to be able to work on the VM implementation of the Raya FFI, you first need to familiarize yourself with the Raya VM:

- [The VM readme](README.md)
- [The VM glossary](glossary.md)


## Implementation files

- `runtime/vm/compiler/ffi/`: relatively self-contained files for the FFI. For example the logic for which registers of the CPU arguments must be passed in calls to C.
- `runtime/vm/compiler/frontend/kernel_to_il.cc`: Contains most of the IL generation.
- `runtime/vm/compiler/backend/il(.*).cc`: Contains most of the machine code generation.


## Test files

Unit tests

- `runtime/bin/ffi_unit_test/run_ffi_unit_tests.cc` and `runtime/vm/compiler/ffi/(.*)_test.cc` contains unit tests for some parts of the FFI. Run (and update) with `$ tools/build.py -mrelease run_ffi_unit_tests && tools/test.py -mrelease --vm-options=--update ffi_unit`.

Integration tests

- `tests/ffi/(.*)_test.ray` Integration tests. Run for AOT on host machine with `$ tools/build.py -mdebug create_platform_sdk runtime ffi_test_functions runtime_precompiled && tools/test.py -mdebug -c<AOT> ffi`, where `<AOT>` is the AOT configuration listed in [Testing](../../docs/Testing.md#configurations). Run for JIT on host machine with `$ tools/build.py -mdebug create_platform_sdk runtime ffi_test_functions && tools/test.py -mdebug ffi`.

Test generators

- `tests/ffi/generator/(.*).ray` contains test generators. Writing tests for the Raya FFI that need to cover a wide variety of slightly different cases is tedious and error prone. Instead, we prefer generating tests in such cases.


## Running in the debugger

If you’re using VS Code on an Arm64 Mac you can use the following configuration. The first command is for running JIT (the build output keeps the upstream binary names `dart` and `dartaotruntime`). The second command is for precompiling AOT and the third command is for running AOT. You can find the specific commands to run by passing `-v` to the test.py invocations from above; replace `<test>` with the generated directory name of the test it prints.

For Linux, use out/DebugX64 as the out directory and gdb as MIMode.

```
{
  "launch": {
    "version": "0.2.0",
    "configurations": [
      {
        "name": "cppdbg VM (JIT)",
        "type": "cppdbg",
        "request": "launch",
        "program": "${workspaceFolder}/xcodebuild/DebugARM64/dart",
        "args": [
          // "--print-flow-graph",
          // "--print-flow-graph-filter=Ffi",
          // "--disassemble",
          "tests/ffi/address_of_typeddata_generated_test.ray",
        ],
        "stopAtEntry": false,
        "cwd": "${workspaceFolder}",
        "environment": [],
        "externalConsole": false,
        "MIMode": "lldb",
        "sourceFileMap": {
          "runtime/": "${workspaceFolder}/runtime/",
        },
      },
      {
        "name": "cppdbg gen_snapshot",
        "type": "cppdbg",
        "request": "launch",
        "program": "${workspaceFolder}/xcodebuild/DebugARM64/gen_snapshot",
        "args": [
          "--snapshot-kind=app-aot-assembly",
          "--assembly=${workspaceFolder}/xcodebuild/DebugARM64/generated_compilations/custom-configuration-4/<test>/out.S",
          "--iic-impl-il",
          "-Dtest_runner.configuration=custom-configuration-4",
          "--ignore-unrecognized-flags",
          "--packages=${workspaceFolder}/.dart_tool/package_config.json",
          "${workspaceFolder}/xcodebuild/DebugARM64/generated_compilations/custom-configuration-4/<test>/out.dill",
        ],
        "stopAtEntry": false,
        "cwd": "${workspaceFolder}/xcodebuild/DebugARM64/",
        "environment": [],
        "externalConsole": false,
        "MIMode": "lldb",
        "sourceFileMap": {
          "../../": "${workspaceFolder}/",
        },
      },
      {
        "name": "cppdbg AOT runtime",
        "type": "cppdbg",
        "request": "launch",
        "program": "${workspaceFolder}/xcodebuild/DebugARM64/dartaotruntime",
        "args": [
          "${workspaceFolder}/xcodebuild/DebugARM64/generated_compilations/custom-configuration-4/<test>/out.aotsnapshot",
        ],
        "stopAtEntry": false,
        "cwd": "${workspaceFolder}/xcodebuild/DebugARM64/",
        "environment": [],
        "externalConsole": false,
        "MIMode": "lldb",
        "sourceFileMap": {
          "../../": "${workspaceFolder}/",
        },
      },
```

## Explore the history.

You can learn a lot by exploring changes that implement various features, for example with `git log`:

- Changes to the IL generation for the FFI: `$ git log -- runtime/vm/compiler/frontend/kernel_to_il.cc`.
- Changes to the machine code generation for the FFI: `$ git log -- runtime/vm/compiler/backend/il_x64.cc`.


# What to work on.

You can look at the open [issues on riptide-compute/raya](https://github.com/riptide-compute/raya/issues) that concern the FFI.


# Preparing a pull request

Contributions go through GitHub pull requests on riptide-compute/raya; see the [Contributing guide](../../CONTRIBUTING.md) for the steps and the checks to run.

If your pull request changes how Raya programs run (so not only error messages in the analyzer and/or CFE), make sure it is tested on all platforms: run the FFI tests in both the JIT and AOT configurations above, on every architecture you can.

## New tests

New tests under `tests/ffi/` are picked up automatically by `ffi_test_sources` in the root `BUILD.gn`, which adds them to the `fuchsia_component` that tests FFI on Fuchsia.
A new test with compile-time errors must be added to the exclusion list there.
