# Getting started with Raya

This page takes you from nothing to a tested, compiled program. It takes about ten minutes. Every command
and every output below was run on a real Raya SDK.

- [Install](#install)
- [Your first program](#your-first-program)
- [A project](#a-project)
- [Add a package](#add-a-package)
- [Test it](#test-it)
- [Compile it to one native executable](#compile-it-to-one-native-executable)
- [JIT, AOT and hot reload](#jit-aot-and-hot-reload)
- [Where to go next](#where-to-go-next)

## Install

Pick one. They all install the same SDK, which gives you one command: `raya`.

| Method | Command |
|---|---|
| Install script (macOS, Linux) | `curl -fsSL https://riptidecompute.com/raya/install.sh \| sh` |
| Install script (Windows PowerShell) | `irm https://riptidecompute.com/install.ps1 \| iex` |
| Homebrew (macOS, Linux) | `brew install riptide-compute/tap/raya` |
| APT (Ubuntu, Debian) | `sudo apt install raya`, after adding Riptide's APT repository ([riptidecompute.com/install](https://riptidecompute.com/install)) |
| Scoop (Windows) | `scoop bucket add riptide https://github.com/riptide-compute/scoop-bucket`, then `scoop install riptide/raya` |
| mise | `mise use -g github:riptide-compute/raya@0.4.1` |
| Download | `raya-0.4.1-<os>-<arch>.zip`, the macOS `.dmg` or the Windows `RayaSetup-0.4.1.exe` from [Releases](https://github.com/riptide-compute/raya/releases) |

> **Platforms:** macOS on Apple silicon (`macos-arm64`) and Intel (`macos-x64`), Linux x64 (`linux-x64`) and
> arm64 (`linux-arm64`), and Windows x64 (`windows-x64`). A zip holds one folder, `raya-sdk/`; put its `bin`
> on your PATH. Each release lists the zips' checksums in `SHA256SUMS`.

Check that it worked:

```sh
raya --version
```

```text
Raya 0.4.1 (Riptide SDK 0.4.1) (...) on "macos_arm64"
```

## Your first program

Raya source files end in `.ray`. A program starts at a top-level function called `main`.

Create `hello.ray`:

<!-- run: raya run -->
```raya
void main() {
  print('Hello, Raya!');
}
```

Run it:

```sh
raya run hello.ray
```

```text
Hello, Raya!
```

`raya run` compiles the file and runs it straight away. There is no separate build step while you work.

## A project

A single file is fine for experiments. As soon as you want dependencies or tests, make a project. A project
is a folder with a `pubspec.yaml`, which names the project and lists what it depends on.

```sh
raya create hello_raya
```

```text
  .gitignore
  analysis_options.yaml
  CHANGELOG.md
  pubspec.yaml
  README.md
  bin/hello_raya.ray
  lib/hello_raya.ray
  test/hello_raya_test.ray

Running pub get...
  Resolving dependencies...
  Downloading packages...
  Changed 50 dependencies!

Created project hello_raya in hello_raya! In order to get started, run the following commands:

  cd hello_raya
  raya run
```

`raya create` downloads the project's dependencies, so it needs a network connection.

What each part is for:

| Path | What it holds |
|---|---|
| `bin/hello_raya.ray` | The program's `main`. `raya run` with no file runs this one. |
| `lib/hello_raya.ray` | Code other files import, as `package:hello_raya/hello_raya.ray`. |
| `test/hello_raya_test.ray` | Tests, run by `raya test`. |
| `pubspec.yaml` | The project's name, SDK constraint and dependencies. |
| `analysis_options.yaml` | Settings for the analyzer and lints. |

`lib/hello_raya.ray`:

```raya-fragment
int calculate() {
  return 6 * 7;
}
```

`bin/hello_raya.ray`:

```raya-fragment
import 'package:hello_raya/hello_raya.ray' as hello_raya;

void main(List<String> arguments) {
  print('Hello world: ${hello_raya.calculate()}!');
}
```

Run it from inside the project:

```sh
cd hello_raya
raya run
```

```text
Hello world: 42!
```

Other templates: `raya create -t <template>` with `cli` (argument parsing), `package` (a library),
`server-shelf` (an HTTP server) or `web`.

## Add a package

Packages come from the package registry. `raya add` adds one to `pubspec.yaml` and
downloads it:

```sh
raya add collection
```

`raya add` is short for `raya pub add`, and `raya get` for `raya pub get`; the `pub` spellings keep
working, so existing tutorials and scripts that use them apply as written. The short names are newer than the 0.0.1 SDK: on
0.0.1, type `raya pub add collection`. The output below is from 0.0.1.

```text
Resolving dependencies...
Downloading packages...
  collection 1.19.1 (from transitive dependency to direct dependency)
Changed 1 dependency!
```

Registry packages are written in the older form. Raya rewrites each one as it downloads it (core-library
imports become `raya:`, source files are renamed to `.ray`), so you import them with `.ray` paths like any other Raya code.
[Packages](tools/packages.md) explains the rewrite, git and path dependencies, and lockfiles.

Use it in `bin/hello_raya.ray`:

```raya-fragment
import 'package:collection/collection.ray';
import 'package:hello_raya/hello_raya.ray' as hello_raya;

void main(List<String> arguments) {
  print('Hello world: ${hello_raya.calculate()}!');
  final words = ['raya', 'is', 'here'];
  print(words.sortedBy<num>((w) => w.length));
}
```

```sh
raya run
```

```text
Hello world: 42!
[is, raya, here]
```

## Test it

Tests use `package:test`, which `raya create` already added. `test/hello_raya_test.ray`:

```raya-fragment
import 'package:hello_raya/hello_raya.ray';
import 'package:test/test.ray';

void main() {
  test('calculate', () {
    expect(calculate(), 42);
  });
}
```

```sh
raya test
```

```text
00:00 +0: loading test/hello_raya_test.ray
00:00 +0: test/hello_raya_test.ray: calculate
00:00 +1: All tests passed!
```

## Compile it to one native executable

`raya run` is for development. To ship a program, compile it ahead of time into one native executable. The
result starts fast, needs no SDK on the machine that runs it, and gets Raya's AOT-only optimizations (see
the next section).

```sh
raya compile exe bin/hello_raya.ray -o hello
./hello
```

```text
Generated: <your project>/hello
Hello world: 42!
```

The executable for this project is about 8 MB. It runs on the same operating system and CPU it was built
on.

## JIT, AOT and hot reload

Raya has two ways to run code, and you use both. **`raya run` uses the JIT** (just-in-time compiler): it
starts from source in a moment, compiles functions as they run, and keeps a VM service open so an IDE
debugger can set breakpoints, inspect values and hot-reload changed code into the running program without
restarting it. **`raya compile exe` uses the AOT** (ahead-of-time) compiler: it compiles the whole program
once, before it runs, into machine code. Several Raya features do their real work only in AOT: value
classes and records turned into registers, native SIMD instructions, numeric loops compiled through LLVM. Your program gives the same answers either way; AOT is where it gets fast. So: develop with
`raya run`, measure and ship with `raya compile exe`.

## Where to go next

- [Migrating existing code](migrating.md): bringing existing code and packages into Raya, and a table of
  every name that changed.
- [Language tour](language/index.md): what Raya adds to the language, one short example each.
- [Packages](tools/packages.md): `raya add`, `raya get`, `pubspec.yaml` and lockfiles.
- [Making Raya code fast](performance/index.md): where the time goes and what to use.
- [The `raya` command](tools/cli.md): every subcommand.
- [FAQ](faq.md) and the [documentation home](README.md).
- [RAYA_PATCHES.md](../../RAYA_PATCHES.md): every change Raya makes, with the test that
  guards it and whether it is in `main` yet.
