# The `raya` command

`raya` is the one command in the Raya SDK. It runs programs, compiles them, creates projects, manages
packages, runs tests, and analyzes and formats code. This page lists every subcommand and the options you
will use, with one real example each and the mistakes people make with it.

Every command and output on this page was run on Raya SDK 0.0.1 on macOS (Apple silicon). Long paths in
output are shortened to `./`.

> **Help text:** parts of the tool's own help text still use older names and links. The commands behave
> as documented here; the help text is being updated.

- [At a glance](#at-a-glance)
- [Global options](#global-options)
- [Getting help](#getting-help)
- **Project:** [create](#raya-create) · [run](#raya-run) · [test](#raya-test) ·
  [add, get, pkg](#raya-add-raya-get-raya-pkg) · [pub](#raya-pub) ·
  [compile](#raya-compile) · [build](#raya-build)
- **Source code:** [analyze](#raya-analyze) · [fix](#raya-fix) · [format](#raya-format)
- **Global tools:** [install](#raya-install) · [installed](#raya-installed) · [uninstall](#raya-uninstall)
- **Tools:** [devtools](#raya-devtools) · [info](#raya-info)
- [VM options](#vm-options)
- [Exit codes](#exit-codes)
- [Common pitfalls](#common-pitfalls)

## At a glance

| Group | Command | What it does |
|---|---|---|
| Project | [`raya create`](#raya-create) | Create a new project from a template |
| | [`raya run`](#raya-run) | Run a `.ray` file, a package executable or a snapshot (JIT) |
| | [`raya test`](#raya-test) | Run the project's tests (`package:test`) |
| | [`raya add`](#raya-add-raya-get-raya-pkg) | Add packages to `pubspec.yaml` and download them (= `raya pub add`) |
| | [`raya get`](#raya-add-raya-get-raya-pkg) | Download the packages `pubspec.yaml` asks for (= `raya pub get`) |
| | [`raya pkg`](#raya-add-raya-get-raya-pkg) | Every other package command: upgrade, remove, outdated, publish… (= `raya pub`) |
| | [`raya pub`](#raya-pub) | The same package commands under the `pub` spelling |
| | [`raya compile`](#raya-compile) | Compile to a native executable, AOT/JIT snapshot, kernel, JavaScript, Wasm or a C shared library |
| | [`raya build`](#raya-build) | Build a CLI app bundle (executable plus native libraries) |
| Source code | [`raya analyze`](#raya-analyze) | Static analysis: errors, warnings, lints |
| | [`raya fix`](#raya-fix) | Apply automated fixes |
| | [`raya format`](#raya-format) | Format source code |
| Global | [`raya install`](#raya-install) | Install a package's executables on your `PATH` |
| | [`raya installed`](#raya-installed) | List installed tools |
| | [`raya uninstall`](#raya-uninstall) | Remove an installed tool |
| Tools | [`raya devtools`](#raya-devtools) | Open DevTools (debugger, profiler, memory view) |
| | [`raya info`](#raya-info) | Print diagnostic information for bug reports |

You can also run a file directly without `run`: `raya hello.ray` is the same as `raya run hello.ray`.

## Global options

These go before the command name.

| Option | Meaning |
|---|---|
| `-v`, `--verbose` | Show additional command output. With `help`, shows hidden options (`raya help -v run`). |
| `--version` | Print the SDK version. |
| `--enable-analytics` / `--disable-analytics` | Turn usage analytics on or off. |
| `--suppress-analytics` | No analytics for this run, without changing the setting. |
| `-h`, `--help` | Print usage. |

```sh
raya --version
```

```text
Raya SDK version: 0.0.1 (Unknown timestamp) on "macos_arm64"
```

## Getting help

```sh
raya help                 # every command
raya help compile         # one command
raya compile exe --help   # one subcommand
raya help -v run          # include options hidden by default
```

---

## Project commands

### `raya create`

Creates a project directory with `pubspec.yaml`, source, tests and lint settings, then runs `raya pub get`.

```text
raya create [arguments] <directory>
```

| Option | Meaning |
|---|---|
| `-t`, `--template` | Template to use (table below). Default `console`. |
| `--[no-]pub` | Run `pub get` after creating the project (default on). Use `--no-pub` offline. |
| `--force` | Create even if the directory already exists. |

| Template | What you get |
|---|---|
| `console` (default) | `bin/<name>.ray`, `lib/<name>.ray`, `test/<name>_test.ray` |
| `cli` | A command-line app with argument parsing (`package:args`) |
| `package` | A library package: `lib/`, `lib/src/`, `example/`, `test/` |
| `server-shelf` | An HTTP server on `package:shelf`, with a `Dockerfile` and tests |
| `web` | A web app using only core libraries: `web/index.html`, `web/main.ray`, `web/styles.css` |

```sh
raya create hello
```

```text
Creating hello using template console...

  .gitignore
  analysis_options.yaml
  CHANGELOG.md
  pubspec.yaml
  README.md
  bin/hello.ray
  lib/hello.ray
  test/hello_test.ray

Running pub get...
  Resolving dependencies...
  Downloading packages...
  Changed 50 dependencies!

Created project hello in hello! In order to get started, run the following commands:

  cd hello
  raya run
```

**Pitfalls**

- The directory name becomes the package name. Use lowercase letters, digits and underscores
  (`my_app`, not `my-app`). `raya create -t server-shelf t_server-shelf` creates a package called
  `t_server_shelf`.
- `pub get` needs the network the first time. Pass `--no-pub` and run `raya get` (`raya pub get` on 0.0.1) later if you are
  offline.
- The `server-shelf` template's `Dockerfile` starts `FROM raya:stable`. No such public image exists yet;
  change the base image before you build it.

### `raya run`

Runs a program in the JIT VM: a `.ray` file, an executable from a package, or a kernel or JIT snapshot.

```text
raya run [vm-options] <file.ray>|<local-package>[:<executable>] [args]
raya run <remote-package>[:<executable>]@[<descriptor>] [args]
```

With no file in a project directory, `raya run` runs `bin/<package name>.ray`.

| Option | Meaning |
|---|---|
| `--enable-experiment=<name>` | Turn on a language experiment, e.g. `raya-data-classes`. See [experiments](experiments.md). |
| `--[no-]enable-asserts` | Run `assert` statements (off by default). |
| `-D`, `--define=<key=value>` | Set a compile-time environment value (`String.fromEnvironment`, …). |
| `--observe[=<port>[/<address>]]` | Start the VM service and DevTools for debugging (default port 8181). |
| `--pause-isolates-on-start` | Wait for a debugger before running `main`. |
| `-r`, `--resident` | Keep a resident front-end compiler for faster repeated starts. |
| `--packages=<path>` | Use this package config instead of the project's. |
| `--verbosity=<level>` | `error`, `warning`, `info` or `all` (default). |

`raya help -v run` lists the rest (timeline recording, VM service options, `--namespace`, root
certificates and so on).

<!-- run: raya run -->
<!-- file: hello.ray -->
<!-- args: world -->
```raya
void main(List<String> args) {
  print('Hello, ${args.isEmpty ? 'Raya' : args.first}!');
}
```

```sh
raya run hello.ray world
```

```text
Hello, world!
```

Running a package executable and a snapshot:

```sh
raya run                  # bin/<package>.ray of the current project
raya run test:test        # the `test` executable of package:test
raya run hello.dill       # a kernel snapshot from `raya compile kernel`
raya run hello.jit        # a JIT snapshot from `raya compile jit-snapshot`
```

**Pitfalls**

- `raya run` options go **before** the file. Anything after the file is passed to your program:
  `raya run main.ray --enable-asserts` gives `--enable-asserts` to `main`, not to the VM.
- Raya VM flags such as `--no-raya-simd` are not `run` options. Put them before `run`, or run the file
  directly: `raya --no-raya-simd run main.ray` or `raya --no-raya-simd main.ray`. See
  [VM options](#vm-options).
- Core libraries are `raya:` (`raya:io`, `raya:typed_data`, `raya:math`). An import that uses the older
  core-library scheme fails with `Error when reading '…:io': StandardFileSystem only supports file:* and
  data:* URIs`.

### `raya test`

Runs tests with the project's `package:test` (a `dev_dependency` in every template).

```text
raya test [arguments] [files or directories]
```

The options come from `package:test`, so `raya test --help` lists them only inside a project that depends
on it. The ones you will use most:

| Option | Meaning |
|---|---|
| `-n`, `--name=<regexp>` | Run only tests whose name matches. |
| `-p`, `--platform=<name>` | `vm` (default), `chrome`, … |
| `-j`, `--concurrency=<n>` | Test files to run at once. |
| `-r`, `--reporter=<name>` | `compact`, `expanded`, `json`, `github`. |
| `--coverage=<dir>` | Collect coverage. |

```sh
raya test
```

```text
00:00 +0: loading test/hello_test.ray
00:00 +0: test/hello_test.ray: calculate
00:00 +1: All tests passed!
```

**Pitfalls**

- Test files must end in `_test.ray` to be found when you pass a directory.
- A test that uses a language experiment needs the same flag: `raya test --enable-experiment=raya-data-classes`.

### `raya add`, `raya get`, `raya pkg`

Short names for the package manager's commands. They take the same options and return the same exit
codes as the `raya pub` commands they stand for:

| Command | Same as |
|---|---|
| `raya add <package>…` | `raya pub add <package>…` |
| `raya get` | `raya pub get` |
| `raya pkg <subcommand>` | `raya pub <subcommand>` (any subcommand in the tables below) |

```sh
raya add characters            # add a dependency
raya add dev:test              # add a dev dependency
raya get --enforce-lockfile    # CI: fail instead of changing pubspec.lock
raya pkg upgrade               # newest allowed versions
raya pkg outdated              # what could be upgraded
```

> **SDK note:** these short names are newer than the 0.0.1 SDK, which answers
> `Could not find a command named "add".` On 0.0.1, use `raya pub add`, `raya pub get` and so on.

[Packages](packages.md) explains the workflow.

### `raya pub`

The package manager under its compatible spelling. `raya pub` takes the subcommands and options that
existing `… pub` instructions and scripts use, so they work as `raya pub …`. [Packages](packages.md) explains the workflow; this is
the command reference.

```text
raya pub [-C <dir>] [-v] <subcommand> [arguments]
```

`-C`, `--directory=<dir>` runs any subcommand in another directory.

**Dependencies**

| Subcommand | What it does | Useful options |
|---|---|---|
| `get` | Resolve `pubspec.yaml`, download packages, write `pubspec.lock` and the package config | `--offline`, `--dry-run`, `--enforce-lockfile` |
| `add <pkg>…` | Add dependencies and run `get`. `dev:pkg` for dev dependencies, `override:pkg` for overrides, `pkg@<descriptor>` for a version, path, git or host | `--dry-run`, `--offline` |
| `remove <pkg>…` | Remove dependencies and run `get` | `--dry-run` |
| `upgrade [pkg…]` | Newest versions allowed by `pubspec.yaml` | `--major-versions` (also edit constraints), `--tighten`, `--unlock-transitive`, `--dry-run` |
| `downgrade [pkg…]` | Oldest allowed versions (to test your lower bounds) | `--tighten`, `--dry-run` |
| `outdated` | Show current, upgradable, resolvable and latest versions | `--json`, `--no-dev-dependencies`, `--prereleases` |
| `deps` | Print the dependency graph | `--style=tree\|compact\|list`, `--json`, `--executables`, `--no-dev` |
| `unpack <pkg>` | Download a package and extract it into `./<pkg>-<version>` | `--output`, `--force`, `--no-resolve` |
| `workspace list` | List the packages in a pub workspace | |

**Publishing and authentication**

| Subcommand | What it does |
|---|---|
| `publish` | Validate and upload the package to its registry (`--dry-run` to only validate, `--force` to skip the prompt) |
| `bump major\|minor\|patch\|breaking` | Increase `version:` in `pubspec.yaml` |
| `login` / `logout` | Sign in to or out of the default registry |
| `token add\|list\|remove <url>` | Manage bearer tokens for other hosted registries |

**Cache and global packages**

| Subcommand | What it does |
|---|---|
| `cache add <pkg>` | Download a package into the cache without a project |
| `cache clean` | Delete the whole package cache |
| `cache repair` | Reinstall every cached package |
| `cache gc` | Remove cached packages no project uses |
| `global activate\|deactivate\|list\|run` | The older way to install tools; prefer [`raya install`](#raya-install) |

```sh
raya pub add characters
```

```text
Resolving dependencies...
Downloading packages...
+ characters 1.4.1
Changed 1 dependency!
```

**Pitfalls**

- `raya pub publish` uploads to the default registry, pub.dev (see [packages.md](packages.md#publishing)) unless `publish_to:`
  says otherwise. Raya has no registry of its own yet, so add `publish_to: none` to every Raya package.
- Git and path dependencies are used as they are; only registry downloads are converted to Raya names
  ([packages.md](packages.md#converting-registry-packages)).
- In `raya pub add`, quote descriptors: `raya pub add "foo@{path: ../foo}"`. Without quotes the shell
  splits them.
- `--enforce-lockfile` is the option for CI: it fails instead of changing `pubspec.lock`.

### `raya compile`

Compiles a program ahead of time. Pick the subcommand for the output you want.

| Subcommand | Output | Run it with |
|---|---|---|
| `exe` | A self-contained native executable | `./app` |
| `aot-snapshot` | AOT machine code without the runtime | `rayaaotruntime app.aot` |
| `jit-snapshot` | A warmed-up JIT snapshot (the program runs once to train it) | `raya run app.jit` |
| `kernel` | Platform-independent kernel (`.dill`) | `raya run app.dill` |
| `js` | JavaScript, compiled by raya2js (an `int` is a JavaScript number, exact only up to 2^53: see the pitfalls below) | a browser or Node.js |
| `wasm` | A WebAssembly (WasmGC) module and a JS loader (`.mjs`), with exact 64-bit integers | a browser with WasmGC |
| `shared` | A C shared library (`.dylib` / `.so`) from functions marked `@pragma('raya:export')` | any C FFI |

Options shared by most subcommands:

| Option | Meaning |
|---|---|
| `-o`, `--output=<file>` | Output file. Default: next to the entry point (`bin/hello.exe` for `exe`). |
| `-D`, `--define=<key=value>` | Compile-time environment values; repeat or comma-separate. |
| `--enable-asserts` | Keep `assert` statements. |
| `-p`, `--packages=<path>` | Package config to compile with. |
| `--verbosity=<level>` | `error`, `warning`, `info`, `all`. |
| `--depfile=<path>` | Write a Ninja depfile for build systems. |

`exe` and `aot-snapshot` also take `-S`, `--save-debugging-info=<path>` (strip debug info into a separate
file), `--target-os` and `--target-arch`. `kernel` takes `--[no-]link-platform` and
`--[no-]embed-sources`. `js` takes `-O0` to `-O4` (default `-O1`; `raya compile js -h -v` lists the rest).
`wasm` takes `--[no-]source-maps`. `shared` takes `--init=<library.ray>`, a library whose
`@pragma('raya:init')` functions run once when the shared library loads.

```sh
raya compile exe bin/hello.ray -o hello
./hello
```

```text
Generated: ./hello
Hello world: 42!
```

The other targets, from the same program:

```sh
raya compile aot-snapshot bin/hello.ray -o hello.aot && rayaaotruntime hello.aot
raya compile jit-snapshot -o hello.jit bin/hello.ray && raya run hello.jit
raya compile kernel bin/hello.ray -o hello.dill && raya run hello.dill
raya compile js bin/hello.ray -o out.js
raya compile wasm bin/hello.ray -o out.wasm     # also writes out.mjs
```

```text
Compiled 10,760,136 input bytes (5,323,695 characters source) to 97,054 characters JavaScript in 0.75 seconds
Generated wasm module 'out.wasm', and JS init file 'out.mjs'.
```

**Pitfalls**

- **`jit-snapshot`: everything after the entry point is a training argument** for the run that warms
  the snapshot, except `-o <file>` right after it, which names the output as for the other subcommands.
  To pass `-o` to your program, put `--` first: `raya compile jit-snapshot bin/hello.ray -- -o x`.
- **`js`: an `int` is a JavaScript number, exact only up to 2^53.** Raya to JS (`raya compile js`)
  stores every `int` in a JavaScript number, which holds integers exactly only up to 2^53
  (9,007,199,254,740,992). An integer literal above that which a number can't hold exactly is a
  compile-time error (`The integer literal 9007199254740993 can't be represented exactly in
  JavaScript.`); arithmetic whose result passes 2^53 rounds without an error, and bitwise operators
  work on 32 bits. The same program on the VM, in a native executable or with Raya to wasm (`raya
  compile wasm`) uses exact 64-bit integers, so compile to wasm when you need them in a browser, or use
  `BigInt`.
- **Cross-compiling does not work yet.** The SDK doesn't include `gen_snapshot` and `rayaaotruntime`
  for other platforms, so `--target-os` / `--target-arch` for another platform says so and exits with
  128. Compile on the platform you target, with its Raya SDK.
- **`compile shared` fails in SDK 0.0.1** with `libraya_runtime not found in <sdk>`: that build does not
  ship the runtime library it links against. A file with no `@pragma('raya:export')` function is rejected
  with `no @pragma('raya:export') functions`.
- Raya VM compiler flags (for example `--parallel-aot-workers=1`) reach the AOT compiler through the
  hidden option `--extra-gen-snapshot-options=<flag,flag>`. See [experiments](experiments.md).
- `exe` output is about 1 MB for a small program; `kernel` output with the platform linked in is about
  8 MB. Use `--no-link-platform` for small kernel files you only `raya run`.

### `raya build`

Builds an application bundle: an AOT executable plus the native libraries its packages' build hooks
produce. Use it instead of `compile exe` when a dependency ships native code.

```text
raya build cli [-t <entry.ray>] [-o <dir>]
```

| Option | Meaning |
|---|---|
| `-t`, `--target=<path>` | Entry point. Optional when `bin/` holds exactly one `.ray` file. |
| `-o`, `--output=<path>` | Output directory; the bundle goes in `<output>/bundle/`. Default `build/cli/macos_arm64/`. |
| `--target-os`, `--target-arch` | Target platform (same limits as `compile`). |
| `-p`, `--packages`, `--verbosity`, `--depfile` | As for `compile`. |
| `--root-package=<name>` | The package whose hooks run, when the entry point is outside the package config. |

```sh
raya build cli -t bin/hello.ray
./build/cli/macos_arm64/bundle/bin/hello
```

```text
Generated: ./build/cli/macos_arm64/bundle/bin/hello
Hello world: 42!
```

The bundle layout is `bundle/bin/<executable>` and `bundle/lib/<dynamic libraries>`. Ship the whole
`bundle/` directory, not just the executable.

---

## Source code commands

### `raya analyze`

Reports errors, warnings and lints for a directory (default: the current one), using
`analysis_options.yaml`.

| Option | Meaning |
|---|---|
| `--fatal-infos` | Exit non-zero on info-level issues too. |
| `--[no-]fatal-warnings` | Exit non-zero on warnings (default on). |

```sh
raya analyze
```

```text
Analyzing hello...
No issues found!
```

**Pitfall:** the analyzer does not read `--enable-experiment` from the command line. Turn experiments on
in `analysis_options.yaml`, or code such as `data class` shows up as syntax errors:

```yaml
analyzer:
  enable-experiment:
    - raya-data-classes
```

### `raya fix`

Applies the automated fixes the analyzer offers (deprecated APIs, lints with fixes).

| Option | Meaning |
|---|---|
| `-n`, `--dry-run` | Show the changes without making them. |
| `--apply` | Make the changes. |
| `--code=<code,…>` | Only fix these diagnostic codes. |

```sh
raya fix --dry-run
```

```text
Computing fixes in hello (dry run)...
Nothing to fix!
```

### `raya format`

Formats source files in place.

| Option | Meaning |
|---|---|
| `-o`, `--output=write\|show\|json\|none` | Where formatted code goes (default `write`: overwrite the files). |
| `--set-exit-if-changed` | Exit 1 if any file changed. Use in CI with `-o none`. |
| `-v --help` | Show every option (line length, language version, …). |

```sh
raya format .
```

```text
Formatted 3 files (0 changed) in 0.01 seconds.
```

**Pitfall:** files with a `data class` need the experiment flag, as for the compilers:
`raya format --enable-experiment=raya-data-classes .`. Without it the formatter stops with a parse error at
`data` ("Formatted no files").

---

## Global tools

### `raya install`

Compiles a package's executables and puts them on your `PATH`. It installs the entries listed under
`executables:` in the package's `pubspec.yaml`.

```text
raya install <package>[@<descriptor>] [--overwrite]
```

| Descriptor | Example |
|---|---|
| Version from the default registry | `raya install <pkg>@^3.0.0` |
| Another registry | `raya install '<pkg>@{hosted: https://my-registry.example, version: ^3.0.0}'` |
| Git | `raya install '<pkg>@{git: {url: https://github.com/<owner>/<repo>, path: <path>}}'` |
| Local path | `raya install '<pkg>@{path: /path/to/<pkg>}'` |

```sh
raya install "t_cli@{path: $PWD/t_cli}"
```

```text
Generated: <temporary directory>/build/bundle/bin/t_cli
Installed: <install dir>/bin/t_cli
'Warning: … installs executables into <install dir>/bin, which is not on your path.
You can fix that by adding this to your shell's config file (.zshrc, .bashrc, .bash_profile, etc.):

  export PATH="$PATH":"<install dir>/bin"
```

`<install dir>` is a per-user folder under `~/Library/Application Support/` on macOS; the warning prints
its full path.

**Pitfalls**

- The help says packages without an `executables:` section install every `bin/*.ray`. In SDK 0.0.1 they
  do not: the command stops with `The pubspec.yaml contained no executables section.` (exit code 255).
  Add the section:

  ```yaml
  executables:
    t_cli:
  ```

- Add the install directory to your `PATH` once, as the warning says.

### `raya installed`

Lists installed tools. `-a`, `--all` also lists bundles on disk with no executable on `PATH`.

```sh
raya installed
```

```text
t_cli 0.0.1 from "./t_cli" at 2026-11-28 13:42:00.815904
```

### `raya uninstall`

Removes every installed version of a tool and its executables.

```sh
raya uninstall t_cli
```

```text
Deleting <install dir>/bin/t_cli
Deleting <install dir>/app-bundles/t_cli/local/
```

---

## Tools

### `raya devtools`

Starts DevTools (debugger, CPU profiler, memory view, network view) and opens it in a browser. Pass a VM
service URI to connect to a program started with `raya run --observe`.

| Option | Meaning |
|---|---|
| `--port=<port>` | Port to serve on (default 9100; `0` picks a free one). |
| `--host=<host>` | Host to serve on (default `localhost`). |
| `--[no-]launch-browser` | Open a browser (default on). |
| `--machine` | JSON output for tools. |
| `--record-memory-profile=<file>` | Run headless and write memory samples. |
| `--app-size-base=<file>` | Open the app size tool with this file. |
| `--version` | Print the DevTools version. |

```sh
raya run --observe bin/hello.ray   # prints a DevTools URL
raya devtools --version
```

```text
DevTools version 2.60.0
```

### `raya info`

Prints the SDK version, OS, locale, the current project's dependencies and the running Raya processes,
for bug reports. `raya info record-performance` records performance data of running tooling processes.

```sh
raya info
```

```text
If providing this information as part of reporting a bug, please review the information
below to ensure it only contains things you're comfortable posting publicly.

#### General info

- Raya 3.13.7 (stable) (Unknown timestamp) on "macos_arm64"
- on macos / Version 27.2.1 (Build 26B131)
- locale is en-US

#### Project info

- sdk constraint: '^3.13.7'
- dependencies: characters, path
- dev_dependencies: lints, test
...
```

**Pitfall:** the "Process info" section lists the full command lines of every running Raya process. Read
it before you paste it anywhere public. The version line shows the language version the SDK implements
(3.13.7), not the Raya SDK version; use `raya --version` for that.

---

## VM options

The Raya VM has its own flags (SIMD, bounds-check removal, value classes, shared data). They are not
options of `raya run`; pass them before the command:

```sh
raya --no-raya-simd run main.ray        # or: raya --no-raya-simd main.ray
raya --experimental-shared-data main.ray
raya --print-flags main.ray             # list every VM flag with its value
```

For AOT code (`raya compile exe` and `aot-snapshot`) the same compiler flags go to the AOT compiler:

```sh
raya compile exe --extra-gen-snapshot-options=--parallel-aot-workers=1 bin/hello.ray -o hello
```

[experiments.md](experiments.md) lists every Raya flag and experiment with what it does.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | Warnings (`analyze`), or changes found with `--set-exit-if-changed` (`format`) |
| 2 | Errors found (`analyze`) |
| 64 | Bad command-line usage |
| 65 | Bad input data (for example an invalid `pubspec.yaml`) |
| 254 | Compile-time error in the program (`raya run`) |
| 255 | Other errors |

## Common pitfalls

| Symptom | Cause | Fix |
|---|---|---|
| `Error when reading '…:io': StandardFileSystem only supports file:* and data:* URIs` | A core-library import under the older scheme | Use `raya:io` (and `raya:core`, `raya:math`, …) |
| `Could not find an option named "--no-raya-simd"` | VM flag placed after `run` | `raya --no-raya-simd run file.ray` |
| `Variables must be declared using the keywords 'const', 'final', 'var'…` on `data class` | Experiment not enabled | `--enable-experiment=raya-data-classes` (and in `analysis_options.yaml` for the analyzer) |
| `… imports raya:concurrent, which needs the VM flag --experimental-shared-data` or `@pragma('vm:shared') in …, which needs the VM flag --experimental-shared-data` (before 0.4.1: `Encountered … when functionality is disabled`, then a crash dump) | `raya:concurrent` or `@pragma('vm:shared')` without the VM flag | `raya --experimental-shared-data run file.ray` |
| `The integer literal … can't be represented exactly in JavaScript.` from `raya compile js` | Raya to JS has 53-bit integers (JavaScript numbers) | `raya compile wasm` for exact 64-bit integers, or `BigInt` |
| `jit-snapshot` file lands in `bin/` | Options after the entry point are training arguments | Put `-o` before the entry point |
| `Channel "stable" requires valid revision.` | Cross-compiling with `--target-os` | Build on the target platform |
| `The pubspec.yaml contained no executables section.` | `raya install` on a package without `executables:` | Add the section |
| `Could not find a command named "add".` | `raya add` / `raya get` on the 0.0.1 SDK | `raya pub add` / `raya pub get` |
| Your program sees `--enable-asserts` in `args` | Option placed after the file | Put `raya run` options before the file |
