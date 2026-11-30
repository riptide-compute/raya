# Packages

A package is a folder with a `pubspec.yaml`. Your program is a package, and so is every library it uses.
This page covers how to add packages, where they come from, how versions are chosen and locked, and how
Raya uses the tens of thousands of existing packages in the registry.

- [The short version](#the-short-version)
- [The commands: `raya add`, `raya get`, `raya pkg`](#the-commands-raya-add-raya-get-raya-pkg)
- [`pubspec.yaml`](#pubspecyaml)
- [Where packages come from](#where-packages-come-from)
  - [The registry (pub.dev)](#the-registry-pubdev)
  - [Git](#git)
  - [A local path](#a-local-path)
- [Converting registry packages](#converting-registry-packages)
- [Versions and the lockfile](#versions-and-the-lockfile)
- [Upgrading](#upgrading)
- [Dev dependencies and overrides](#dev-dependencies-and-overrides)
- [Publishing](#publishing)
- [The package cache](#the-package-cache)
- [Environment variables](#environment-variables)
- [Common problems](#common-problems)

## The short version

```sh
raya create -t console hello_pkg   # a project with a pubspec.yaml
cd hello_pkg
raya add characters                # add a package and download it
raya run                           # use it
```

`raya add` writes the dependency into `pubspec.yaml`, picks a version that works with everything else you
depend on, downloads it, and records the exact version in `pubspec.lock`. Commit both files. Anyone who
clones the project runs `raya get` and gets the same versions.

> **SDK note:** `raya add`, `raya get` and `raya pkg` are new and are not in the 0.0.1 SDK. On 0.0.1, use
> the `raya pub` spelling shown next to each command below; it does the same thing. Output on this page
> was produced with `raya pub` on the 0.0.1 SDK.

## The commands: `raya add`, `raya get`, `raya pkg`

Raya's package manager is pub. Raya gives its most used commands short names:

| Raya command | Same as | What it does |
|---|---|---|
| `raya add <package>…` | `raya pub add` | Add dependencies to `pubspec.yaml` and download them |
| `raya get` | `raya pub get` | Download everything `pubspec.yaml` asks for; write `pubspec.lock` |
| `raya pkg <subcommand>` | `raya pub <subcommand>` | Every other package command: `upgrade`, `remove`, `outdated`, `deps`, `publish`, … |

The short names take exactly the same options and return the same exit codes. `raya pub …` keeps working
unchanged as the compatible spelling, so existing tutorials and scripts that say `… pub add` or
`… pub get` work with `raya pub add` and `raya pub get`. Use whichever you like; this documentation uses the short names.

The full list of subcommands and their options is in [the `raya` command](cli.md#raya-pub).

## `pubspec.yaml`

`raya create` writes one for you. For a console app it looks like this:

```yaml
name: hello_pkg
description: A sample command-line application.
version: 1.0.0
# repository: https://github.com/my_org/my_repo

environment:
  sdk: ^3.13.7

# Add regular dependencies here.
dependencies:
  path: ^1.9.0

dev_dependencies:
  lints: ^6.0.0
  test: ^1.25.6
```

| Field | Meaning |
|---|---|
| `name` | The package name. Other code imports it as `package:<name>/...`. Lowercase with underscores. |
| `version` | This package's version ([semantic versioning](https://semver.org)). Needed only to publish. |
| `environment: sdk:` | The language versions the package works with. `^3.13.7` is the language version Raya implements, so it is right for Raya code. It is not the Raya SDK version. |
| `dependencies` | Packages your code imports. |
| `dev_dependencies` | Packages only your tests and tools import (`test`, `lints`). They are not passed on to packages that depend on yours. |
| `publish_to` | Where `publish` uploads. Set `none` for anything private ([Publishing](#publishing)). |

A dependency is a name and either a version constraint or a source:

```yaml
dependencies:
  characters: ^1.4.1          # from the registry, any 1.x from 1.4.1
  greet:
    path: ../greet            # a folder on disk
  tools:
    git:                      # a git repository
      url: https://github.com/example/tools.git
      ref: main               # branch, tag or commit; optional
      path: packages/tools    # folder inside the repository; optional
```

`^1.4.1` means "1.4.1 or later, but below 2.0.0": the versions that promise to be compatible. You can also
write ranges (`'>=1.4.0 <1.6.0'`), an exact version (`1.4.1`) or `any`.

## Where packages come from

### The registry (pub.dev)

By default packages come from pub.dev, the public package registry. That gives Raya tens of thousands of
packages from day one, and [Converting registry packages](#converting-registry-packages) explains how Raya
uses them.

```sh
raya add characters
# or: raya pub add characters
```

```text
Resolving dependencies...
Downloading packages...
+ characters 1.4.1
Changed 1 dependency!
```

Use it:

```raya-fragment
import 'package:characters/characters.ray';

void main() {
  const word = 'café👍';
  print('${word.length} code units, ${word.characters.length} characters');
}
```

```sh
raya run
```

```text
6 code units, 5 characters
```

(`String.length` counts UTF-16 code units, and the emoji takes two. `characters` counts what a reader sees.)

To use another registry for one package, give it a `hosted` source:

```yaml
dependencies:
  internal_utils:
    hosted: https://packages.example.com
    version: ^2.0.0
```

To change the default registry for everything, set `PUB_HOSTED_URL`.

### Git

A git dependency is a repository, at a branch, tag or commit. Pub records the exact commit in
`pubspec.lock`, so the build stays the same until you upgrade.

```sh
raya add "greet:{git: {url: ../greet, ref: main}}"
# or: raya pub add "greet:{git: {url: ../greet, ref: main}}"
```

```text
Resolving dependencies...
Downloading packages...
+ greet 0.1.0 from git ../greet at 10360c
Changed 1 dependency!
```

The URL can be anything `git clone` accepts: `https://github.com/example/greet.git`, an SSH address, or,
as here, a repository on disk.

**Git dependencies are used exactly as they are in the repository.** Raya does not convert them the way it
converts registry downloads ([Converting registry packages](#converting-registry-packages)). The repository must already be in Raya form: `.ray` files and
`raya:` imports. If it holds code in the older form, the compile fails on the first core-library import, with
`Error when reading '…:math': StandardFileSystem only supports file:* and data:* URIs` pointing at a file
under `~/.raya/pub-cache/git/`.

To use such a package from git, convert the repository once (rename its source files to `.ray` and its
core-library imports to `raya:`) or use its published version from the registry.

Quote the descriptor so the shell passes the braces through.

### A local path

A path dependency is a folder on your machine, used in place: edit the folder and the next run sees the
change. This is the way to split one project into several packages, or to work on a library and an app
together.

```sh
raya add "greet:{path: ../greet}"
# or: raya pub add "greet:{path: ../greet}"
```

```text
Resolving dependencies...
Downloading packages...
+ greet 0.1.0 from path ../greet
Changed 1 dependency!
```

Like git dependencies, path dependencies are not converted. A package that depends on a path can't be
published, because the path means nothing on anyone else's machine.

## Converting registry packages

Packages in the registry are written in the older form: they import the core libraries under the older
scheme, and their source files use the older extension. Raya knows only `raya:` libraries and `.ray` files. Waiting for every author to publish a Raya
version would leave Raya without an ecosystem, so Raya's package manager converts each package once, while
it unpacks it into the cache:

| In the package | After conversion |
|---|---|
| Core-library imports and exports (the `math` library, say) | `import 'raya:math';` |
| `lib/src/foo.<old extension>`, and every reference to it | `lib/src/foo.ray` |
| The `library.io` environment name used by conditional imports and `bool.fromEnvironment` | `raya.library.io` (also `raya.vm.*`, `raya.tool.*`, `raya.developer.*`, `raya.isVM`) |

That is why you import a registry package with a `.ray` path (`package:characters/characters.ray`). Packages
written in plain code (no UI framework, no native code Raya doesn't build) work this way without changes. You never edit the
converted files, and you don't need to do anything to trigger the conversion; `raya add` and `raya get`
do it.

Only registry downloads are converted. [Git](#git) and [path](#a-local-path) dependencies are used as
they are.

## Versions and the lockfile

When you run `raya get` (or `raya add`), pub looks at every constraint in your `pubspec.yaml` and in the
`pubspec.yaml` of everything you depend on, and picks one version of each package that satisfies all of
them. It writes the result to `pubspec.lock`:

```yaml
  characters:
    dependency: "direct main"
    description:
      name: characters
      sha256: faf38497bda5ead2a8c7615f4f7939df04333478bf32e4173fcb06d428b5716b
      url: "https://pub.dev"
    source: hosted
    version: "1.4.1"
```

A git dependency's entry records the exact commit (`resolved-ref`); a path dependency's records the path.

Once `pubspec.lock` exists, `raya get` uses the locked versions and only changes them when `pubspec.yaml`
no longer allows them. So:

- **Commit `pubspec.lock` for programs.** Everyone, and your CI, builds the same versions.
- **For a library you publish**, the lockfile is used only while you develop it; packages that depend on
  yours resolve their own versions.
- **In CI**, run `raya get --enforce-lockfile` (or `raya pub get --enforce-lockfile`). It fails instead of
  changing the lockfile, and checks each downloaded archive against the recorded `sha256`.

To see what was chosen:

```sh
raya pkg deps --style=compact
# or: raya pub deps --style=compact
```

```text
…
hello_pkg 1.0.0

dependencies:
- characters 1.4.1
- greet 0.1.0
- path 1.9.1

dev dependencies:
- lints 6.1.0
...
```

(The first lines, left out here, name SDK versions the package tooling reports, not the Raya SDK version.)

## Upgrading

| Command | Same as | What it does |
|---|---|---|
| `raya pkg outdated` | `raya pub outdated` | Show current, upgradable, resolvable and latest versions |
| `raya pkg upgrade` | `raya pub upgrade` | Move to the newest versions `pubspec.yaml` allows; rewrites the lockfile |
| `raya pkg upgrade --major-versions` | `raya pub upgrade --major-versions` | Also raise the constraints in `pubspec.yaml` to the latest major versions |
| `raya pkg downgrade` | `raya pub downgrade` | Move to the oldest allowed versions, to check your lower bounds |
| `raya pkg remove <package>` | `raya pub remove <package>` | Remove a dependency |

## Dev dependencies and overrides

```sh
raya add dev:test              # a dev dependency (raya pub add dev:test)
raya add override:path:1.9.0   # force one version everywhere (raya pub add override:path:1.9.0)
```

An override (`dependency_overrides:` in `pubspec.yaml`) replaces a package for the whole build, whatever
other packages ask for. Use it to try a fix before it is released, then remove it.

## Publishing

`raya pkg publish` (`raya pub publish`) uploads to the registry named in `publish_to:`, and **by default
that is pub.dev**. Raya does not have its own registry yet, and a package with `.ray` files and `raya:`
imports would not work for the other users of that registry.

Until Raya has its own registry, put this in every Raya package's `pubspec.yaml`:

```yaml
publish_to: none
```

Pub then refuses to publish the package at all, which also protects private code from being uploaded by
mistake. Share Raya packages through git or path dependencies in the meantime.

`raya pkg publish --dry-run` checks a package without uploading it.

## The package cache

Downloaded packages live in one cache per user, shared by every project:

| | Location |
|---|---|
| macOS and Linux | `~/.raya/pub-cache` |
| Windows | `%LOCALAPPDATA%\Raya\PubCache` |

Raya uses its own cache, not the shared `~/.pub-cache`, because the packages in it are converted: other
tools could not use them, and Raya could not use theirs unconverted. Registry packages are in `hosted/pub.dev/<name>-<version>/`, git
checkouts in `git/`.

The cache is safe to delete; `raya get` downloads what a project needs again. `raya pkg cache clean`
empties it and `raya pkg cache repair` downloads every cached package again.

Each project also has a folder with its resolved package locations (`package_config.json`). Newer builds
write it to `.raya_tool/` and still read the older tool folder if a project has one; the 0.0.1 SDK writes
only the older folder. Both are generated: keep them out of version control (`raya create`'s `.gitignore` does).

## Environment variables

| Variable | Default | Effect |
|---|---|---|
| `PUB_HOSTED_URL` | `https://pub.dev` | The default registry |
| `PUB_CACHE` | `~/.raya/pub-cache` | Where packages are downloaded and converted |

## Common problems

| Symptom | Cause | Fix |
|---|---|---|
| `Could not find a command named "add".` (or `"get"`) | An SDK older than the short commands (0.0.1) | `raya pub add`, `raya pub get` |
| `Error when reading '…:math': StandardFileSystem only supports file:* and data:* URIs` in a file under `pub-cache/git/` | A git dependency in the older form; git dependencies aren't converted | Convert the repository to Raya form, or use the registry release |
| `Error when reading '.../foo.<old extension>'` from your own import | Importing a registry package with its original file name | Import `package:foo/foo.ray` |
| The shell reports a syntax error, or `add` takes only part of the descriptor | Unquoted `{...}` descriptor | Quote it: `raya add "foo:{path: ../foo}"` |
| `publish` starts uploading a private package | No `publish_to:` | Add `publish_to: none` |
| CI builds different versions than your machine | `pubspec.lock` not committed, or CI runs `upgrade` | Commit the lockfile; run `raya get --enforce-lockfile` |
