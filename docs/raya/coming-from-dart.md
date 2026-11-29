# Coming from Dart

Raya grew from Dart 3.13.7, so your Dart code, your pub packages and the tools you know come with you on day one.
If you know Dart, you already know almost all of Raya. This page lists what stays the same, what changes, and why.

- [What is the same](#what-is-the-same)
- [What is different](#what-is-different)
- [Dart to Raya, name by name](#dart-to-raya-name-by-name)
- [Packages from pub.dev](#packages-from-pubdev)
- [Raya experiments](#raya-experiments)
- [Keeping code portable to stock Dart](#keeping-code-portable-to-stock-dart)

## What is the same

The language is Dart 3.13's language. Raya adds to it; it does not take anything away.

- **Syntax and semantics**: classes, mixins, extension types, records, patterns, `switch` expressions,
  `async`/`await`, generators. Code means what it means in Dart.
- **Sound null safety**, unchanged.
- **Isolates**, `Isolate.run`, ports and message passing, unchanged.
- **The package system**: `pubspec.yaml`, `pubspec.lock`, version solving, and the
  [pub.dev](https://pub.dev) registry.
- **The tool's commands**: `run`, `create`, `pub`, `test`, `compile`, `analyze`, `format`, `fix`,
  `devtools`, with the same options.
- **The SDK constraint**: `environment: sdk: ^3.13.7` in `pubspec.yaml`. It names the Dart language version
  Raya implements.

A quick check that ordinary Dart code runs unchanged:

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

The only visible change is the first line: `raya:isolate` instead of `dart:isolate`.

## What is different

### Source files are `.ray`

Raya source files end in `.ray`, and imports between them name `.ray` files:
`import 'package:my_app/my_app.ray';`. The extension makes it clear which toolchain a file is written for.
`raya run` will still run a file that ends in `.dart`.

### Core libraries use the `raya:` scheme

The core libraries are the same libraries under a new scheme: `raya:core`, `raya:async`, `raya:collection`,
`raya:convert`, `raya:math`, `raya:typed_data`, `raya:io`, `raya:isolate`, `raya:ffi`, `raya:concurrent`
and the rest. `raya:core` is imported for you, as `dart:core` is in Dart.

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

The `dart:` scheme is gone, not aliased. Importing `dart:math` in a `.ray` file is a compile-time error:

```text
dartscheme.ray:1:8: Error: Error when reading 'dart:math': StandardFileSystem only supports file:* and data:* URIs
import 'dart:math';
       ^
```

The environment names used by conditional imports changed the same way: `dart.library.io` is
`raya.library.io`.

<!-- run: raya run -->
```raya
void main() {
  print(const bool.fromEnvironment('raya.library.io'));
  print(const bool.fromEnvironment('dart.library.io'));
}
```

```text
true
false
```

So a conditional import is written `if (raya.library.io) 'io_impl.ray'`.

### The tool is `raya`

Every `dart` command is a `raya` command: `raya run`, `raya pub get`, `raya compile exe`, and so on.
Package commands also have short names: `raya add` (= `raya pub add`), `raya get` (= `raya pub get`) and
`raya pkg …` (= `raya pub …`). The `pub` spellings keep working; the short names are newer than the 0.0.1
SDK. See [Packages](tools/packages.md).
`raya --version` prints the Raya SDK version; `raya info` shows the Dart version it is based on.

### Raya experiments

Raya's language additions are behind experiment flags, exactly like Dart's own experiments. See
[Raya experiments](#raya-experiments) below.

### Shared data works on stable builds

Upstream Dart allows `--experimental-shared-data` (shared statics with `@pragma('vm:shared')`, and the
`raya:concurrent` library) only on its dev and main channels. Raya allows it on every build. See
[Shared data](language/shared-data.md).

## Dart to Raya, name by name

| In Dart | In Raya | Notes |
|---|---|---|
| `main.dart` | `main.ray` | `.dart` files still run. |
| `import 'dart:math';` | `import 'raya:math';` | `dart:` imports are an error. |
| `import 'package:x/x.dart';` | `import 'package:x/x.ray';` | |
| `dart.library.io` (conditional imports, `bool.fromEnvironment`) | `raya.library.io` | Also `dart.vm.*`, `dart.tool.*`, `dart.developer.*`, `dart.isVM`. |
| `dart run`, `dart test`, `dart compile exe` … | `raya run`, `raya test`, `raya compile exe` … | Same options. |
| `dart pub add`, `dart pub get`, `dart pub upgrade` | `raya add`, `raya get`, `raya pkg upgrade` | `raya pub add` and the other `pub` spellings work too. |
| `dart --version` | `raya --version` | Prints `Raya SDK version: …`. |
| `~/.pub-cache` | `~/.raya/pub-cache` | Packages there are already rewritten for Raya. |
| `.dart_tool/package_config.json` | `.raya_tool/package_config.json` | In `main`; Raya reads an existing `.dart_tool/` too. The 0.0.1 SDK build still writes `.dart_tool/`. |
| Packages from pub.dev, used as published | Rewritten to Raya names on download | See [below](#packages-from-pubdev). |
| `freezed` / `equatable` for `==`, `hashCode`, `copyWith` | `data class` | Experiment `raya-data-classes`. [Data classes](language/data-classes.md). |
| `json_serializable` + `build_runner` | `toJson` / `fromJson` on data classes | Generated with the data class. [Data classes](language/data-classes.md#json). |
| A small immutable class that allocates on every operation | `@pragma('raya:value')` value class | No identity; kept in registers in AOT code. [Value classes](language/value-classes.md). |
| `--experimental-shared-data`: dev and main channels only | Works on every Raya build | [Shared data](language/shared-data.md). |
| `const-functions` experiment (unfinished upstream) | `raya-const-functions` | In `main`, not in the 0.0.1 SDK. [Const functions](language/const-functions.md). |

## Packages from pub.dev

Raya only knows `raya:` libraries and `.ray` files, but pub.dev packages are written for Dart. Rather than
make you wait for every package author, Raya's package manager rewrites each package once, as it unpacks it
into the cache:

- `dart:x` imports and exports become `raya:x`;
- `.dart` file names become `.ray`, and every reference to them follows;
- the environment names `dart.library.*`, `dart.vm.*`, `dart.tool.*`, `dart.developer.*` and `dart.isVM`
  become `raya.*`.

After `raya add collection` (`raya pub add collection` on 0.0.1), the package's `lib/` folder in
`~/.raya/pub-cache/hosted/pub.dev/collection-1.19.1/` holds `algorithms.ray`, `collection.ray`,
`equality.ray`, `iterable_zip.ray`, `priority_queue.ray`, `wrappers.ray` and `src/`, and its sources import
`raya:collection`, `raya:typed_data` and `raya:math`. You never edit these files;
`raya get` produces them. Git and path dependencies are not converted; [Packages](tools/packages.md)
explains why and what to do.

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
- shared data is a VM flag (`--experimental-shared-data`), as in Dart.

## Keeping code portable to stock Dart

Raya's rule is that stock Dart can still run code written for Raya once the `raya:` names are mapped back:
pragmas are ignored there, and language changes stay behind flags. One thing to watch: a value class
that declares neither `==` nor `hashCode` gets both generated by Raya. Stock Dart ignores the pragma, so
there the class has identity equality. If you compile the same code with both, declare `==` and
`hashCode` yourself.
