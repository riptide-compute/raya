# Migrating existing code

Code written for the language Raya grew from, and the existing packages in the package registry, come with
you on day one. If you know that language, you already know almost all of Raya. This page explains how to
bring existing code and packages into Raya, what stays the same, what changes, and what Raya adds.

- [What is the same](#what-is-the-same)
- [What is different](#what-is-different)
- [Name by name](#name-by-name)
- [Packages from the registry](#packages-from-the-registry)
- [Raya experiments](#raya-experiments)
- [Keeping code portable](#keeping-code-portable)

## What is the same

Raya adds to the language; it does not take anything away.

- **Syntax and semantics**: classes, mixins, extension types, records, patterns, `switch` expressions,
  `async`/`await`, generators. Existing code means what it meant before.
- **Sound null safety**, unchanged.
- **Isolates**, `Isolate.run`, ports and message passing, unchanged.
- **The package system**: `pubspec.yaml`, `pubspec.lock`, version solving, and the package registry.
- **The tool's commands**: `run`, `create`, `pub`, `test`, `compile`, `analyze`, `format`, `fix`,
  `devtools`, with the same options.
- **The SDK constraint**: `environment: sdk: ^3.13.7` in `pubspec.yaml`. It names the language version
  Raya implements, not the Raya SDK version.

A quick check that ordinary existing code runs unchanged:

<!-- run: raya run -->
```raya
import 'raya:isolate';

int fib(int n) => n < 2 ? n : fib(n - 1) + fib(n - 2);

String greet(String? name) => 'Hello, ${name ?? 'stranger'}!';

Future<void> main() async {
  print(greet('Ada'));
  print(greet(null));
  final results = await Future.wait([
    Isolate.run(() => fib(25)),
    Isolate.run(() => fib(26)),
  ]);
  print(results);
}
```

```text
Hello, Ada!
Hello, stranger!
[75025, 121393]
```

The only line you change is the first: the core library is imported as `raya:isolate`.

## What is different

### Source files are `.ray`

Raya source files end in `.ray`, and imports between them name `.ray` files:
`import 'package:my_app/my_app.ray';`. The extension makes it clear which toolchain a file is written for.
To bring a source tree over, rename its files to `.ray` and update the imports that name them. `raya run`
still runs a file with the older extension, so you can move one file at a time.

### Core libraries use the `raya:` scheme

The core libraries are the same libraries under the `raya:` scheme: `raya:core`, `raya:async`,
`raya:collection`, `raya:convert`, `raya:math`, `raya:typed_data`, `raya:io`, `raya:isolate`, `raya:ffi`,
`raya:concurrent` and the rest. `raya:core` is imported for you.

<!-- run: raya run -->
```raya
import 'raya:math';

void main() {
  print(sqrt(2));
  print(Uri.parse('raya:core').scheme);
}
```

```text
1.4142135623730951
raya
```

The older scheme is gone, not aliased. Importing a core library under it in a `.ray` file is a
compile-time error:

```text
Error: Error when reading '…:math': StandardFileSystem only supports file:* and data:* URIs
```

So the one edit every file needs is its core-library imports: `import 'raya:math';`, `import 'raya:io';`
and so on.

The environment names used by conditional imports changed the same way, to `raya.library.io`,
`raya.vm.*`, `raya.tool.*`, `raya.developer.*` and `raya.isVM`:

<!-- run: raya run -->
```raya
void main() {
  print(const bool.fromEnvironment('raya.library.io'));
}
```

```text
true
```

So a conditional import is written `if (raya.library.io) 'io_impl.ray'`.

### The tool is `raya`

Every command you know is a `raya` command: `raya run`, `raya test`, `raya compile exe`, and so on.
Package commands lead with short names: `raya add`, `raya get` and `raya pkg …`. `raya pub add`,
`raya pub get` and `raya pub …` are the compatible spelling, so existing instructions and scripts that use
`pub` keep working. The short names are newer than the 0.0.1 SDK; on 0.0.1 use `raya pub`. See
[Packages](tools/packages.md).

`raya --version` prints the Raya SDK version; `raya info` shows the language version it implements.

### The project folder is `.raya_tool/`

`raya get` writes each project's resolved package locations to `.raya_tool/package_config.json`. Raya
still reads the older tool folder if a project already has one, so an existing checkout works before you
run `raya get`. The 0.0.1 SDK writes only the older folder. Both are generated; keep them out of version
control.

### Raya experiments

Raya's language additions are behind experiment flags, so turning one on is always your choice. See
[Raya experiments](#raya-experiments) below.

### Shared data works on stable builds

`--experimental-shared-data` (shared statics with `@pragma('vm:shared')`, and the `raya:concurrent`
library) works on every Raya build, stable releases included. See [Shared data](language/shared-data.md).

## Name by name

| In existing code | In Raya | Notes |
|---|---|---|
| `main.<old extension>` | `main.ray` | Files with the older extension still run. |
| Core-library imports under the older scheme | `import 'raya:math';` | The older scheme is an error. |
| `import 'package:x/x.<old extension>';` | `import 'package:x/x.ray';` | |
| The `library.io` environment name (conditional imports, `bool.fromEnvironment`) | `raya.library.io` | Also `raya.vm.*`, `raya.tool.*`, `raya.developer.*`, `raya.isVM`. |
| `… run`, `… test`, `… compile exe` | `raya run`, `raya test`, `raya compile exe` … | Same options. |
| `… pub add`, `… pub get`, `… pub upgrade` | `raya add`, `raya get`, `raya pkg upgrade` | `raya pub add` and the other `pub` spellings work too. |
| `… --version` | `raya --version` | Prints `Raya SDK version: …`. |
| `~/.pub-cache` | `~/.raya/pub-cache` | Packages there are already rewritten for Raya. |
| The older tool folder | `.raya_tool/package_config.json` | Raya reads an existing older folder too. The 0.0.1 SDK still writes the older one. |
| Registry packages, used as published | Rewritten to Raya names on download | See [below](#packages-from-the-registry). |
| `freezed` / `equatable` for `==`, `hashCode`, `copyWith` | `data class` | Experiment `raya-data-classes`. [Data classes](language/data-classes.md). |
| `json_serializable` + `build_runner` | `toJson` / `fromJson` on data classes | Generated with the data class. [Data classes](language/data-classes.md#json). |
| A small immutable class that allocates on every operation | `@pragma('raya:value')` value class | No identity; kept in registers in AOT code. [Value classes](language/value-classes.md). |
| `--experimental-shared-data` limited to pre-release channels | Works on every Raya build | [Shared data](language/shared-data.md). |
| The unfinished `const-functions` experiment | `raya-const-functions` | In `main`, not in the 0.0.1 SDK. [Const functions](language/const-functions.md). |

## Packages from the registry

Raya only knows `raya:` libraries and `.ray` files, but the existing packages in the registry use the older
scheme and file extension. Rather than make you wait for every package author, Raya's package manager
rewrites each package once, as it unpacks it into the cache:

- core-library imports and exports become `raya:` imports and exports;
- source files are renamed to `.ray`, and every reference to them follows;
- the environment names used by conditional imports become `raya.library.*`, `raya.vm.*`, `raya.tool.*`,
  `raya.developer.*` and `raya.isVM`.

So you bring in a registry package the same way you add any dependency:

```sh
raya add collection        # or: raya pub add collection
```

After that, the package's `lib/` folder in `~/.raya/pub-cache/hosted/pub.dev/collection-1.19.1/` holds
`algorithms.ray`, `collection.ray`, `equality.ray`, `iterable_zip.ray`, `priority_queue.ray`,
`wrappers.ray` and `src/`, and its sources import `raya:collection`, `raya:typed_data` and `raya:math`.
You import it as `package:collection/collection.ray` and never edit these files; `raya get` produces them.

Git and path dependencies are not converted: they must already be in Raya form. To bring one of your own
packages over, convert it once (rename its files to `.ray`, its core-library imports to `raya:`) and depend
on it by git or path. [Packages](tools/packages.md) explains why and what to do.

## Raya experiments

Language changes in Raya stay behind a flag until they are finished, so that turning one on is always your
choice. Pass the flag to every command that compiles or analyzes code:

```sh
raya run --enable-experiment=raya-data-classes bin/main.ray
raya test --enable-experiment=raya-data-classes
raya compile exe --enable-experiment=raya-data-classes bin/main.ray -o main
```

For the analyzer and your IDE, enable it in `analysis_options.yaml`:

```yaml
analyzer:
  enable-experiment:
    - raya-data-classes
```

| Experiment | What it adds | Status |
|---|---|---|
| `raya-data-classes` | `data class`: `==`, `hashCode`, `toString`, `copyWith`, `toJson`, `fromJson` from the primary constructor | In `main` and the 0.0.1 SDK |
| `raya-const-functions` | Functions marked `const` that run at compile time | In `main`; not in the 0.0.1 SDK |

[Experiments and VM flags](tools/experiments.md) lists every experiment and VM flag.

Some Raya features need no experiment, because they don't change what a program means:

- value classes (`@pragma('raya:value')`) and allocation-free records are optimizations; a program gives
  the same results with or without them;
- shared data is a VM flag (`--experimental-shared-data`).

## Keeping code portable

Code written for Raya stays close to the language it grew from: once the `raya:` names and `.ray` file
names are mapped back, other toolchains can still run it. Toolchains that don't know Raya's pragmas ignore
them, and language changes stay behind flags. One thing to watch: a value class that declares neither `==`
nor `hashCode` gets both generated by Raya. A toolchain that ignores the pragma gives the class identity
equality instead. If you compile the same code with both, declare `==` and `hashCode` yourself.
