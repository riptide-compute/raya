# Language versions and experiments

This page explains how language versions and experiment flags interact, and the process for working with them.
The key ideas:

- Every major and minor (".0") release of the SDK creates a new language version. A shipped language
  version's meaning is fixed by how it behaves in that release.
- At any time there is one "in-progress" language version, with a family of related languages, one for each
  combination of experiments.
- Language versions, experiment flags and the special handling of the core libraries are all ways to choose
  which of these languages a library targets.

The version numbers below (X.Y, X.Y+1) are placeholders.

## Language versions

There is an ordered series of shipped language versions. Each is a different language. They may be
incompatible with each other (in practice they are mostly compatible). Each library targets, or is "written
in", a *single* language version, and a program can mix libraries written in different versions: one SDK
supports several language versions at once.

Each time a major or minor release of the SDK ships, its language version is fixed for good. Patch releases
(X.Y.1) don't create new language versions: SDK X.Y.0 and X.Y.1 both contain language version X.Y. So breaking
language changes can't ship in patch releases; they would break every library that already targets that
version.

### The in-progress version

There is also always an **in-progress language version**: the one the next release will ship. It is not fixed;
its behavior can change while it is developed.

### Experimental languages

Next to the in-progress version are its **experimental languages**, one for each combination of experiment
flags. If X.Y+1 is in progress and there are experiments `a` and `b`, then all of these exist side by side:

- "X.Y+1": the language you get from `main` with no experiments.
- "X.Y+1 with a", "X.Y+1 with b", and "X.Y+1 with a and b".

Think of each as its own language with its own syntax and semantics. An experiment flag doesn't "turn on a
feature"; the feature already exists in another language, and the question is which libraries move over to it.

```
┌──────── shipped ─────────┐ ┌─ in-progress ──────────┐
older... ┄─ X.Y-2 ─ X.Y-1 ─ X.Y ─ X.Y+1
                                   │
            ┌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌┐     X.Y+1 with a
            ╎      no       ╎      │
            ╎   languages   ╎     X.Y+1 with b
            ╎    here...    ╎      │
            └╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌┘     X.Y+1 with a and b
                                   ┆
                                  other combinations...
```

There are no combinations of a *shipped* version and an experiment. **You can't turn on an experiment in a
library that targets a shipped language version.**

## Selecting a language

The first step in choosing a library's language is choosing the version number. In priority order:

1. A language version comment at the top of the library selects that version for the library.

2. For other libraries in a package, `package_config.json` (in `.raya_tool/`) gives their language version.
   The package manager writes it from the SDK constraints in the packages' `pubspec.yaml` files.

3. If a package has no SDK constraint, `package_config.json` has no language version for it, and its
   libraries use the current SDK's version.

4. A library that isn't part of a package also uses the current SDK's version.

### SDK version to language version

The current SDK version is the version `raya --version` reports. **The language version of an SDK is the major
and minor part of that version.** So a release X.Y.3 has language version X.Y, and a development build of the
next release has the in-progress language version.

In this repository the SDK version comes from `tools/VERSION`, but the language version is stored separately as
`current-version` in [`tools/experimental_features.yaml`](../../tools/experimental_features.yaml), so release
bookkeeping can't change the language version by accident.

### SDK constraint to language version

**A package's default language version is the language version of its SDK constraint's minimum.** For example:

- `>=X.Y.0 <X+1.0.0` gives X.Y.
- `>=X.Y.3 <X+1.0.0` gives X.Y (a patch minimum still means X.Y).
- `>=X.Y+1.0-dev.1 <X+1.0.0` gives X.Y+1, the in-progress version.

This lets packages target a language version that only exists in development builds, or require a patch
release for its fixes without changing language.

## Experiment flags

To use an experimental feature, a library must be on one of the in-progress version's experimental languages.
Experiment flags get it there. Passing flags to a tool (or listing them in `analysis_options.yaml`) means:
**treat every user library that targets the in-progress version as targeting the given experimental language
instead.**

This applies only to the in-progress version. A flag has no effect on a library that targets a shipped version.

A release doesn't turn on every experiment that exists at that point. Unless an experiment is deliberately
shipped (on by default, flag retired), it carries forward to the next in-progress version. The day X.Y+1 ships,
an experiment `a` that didn't ship stops affecting X.Y+1 and starts affecting X.Y+2. Libraries that use it must
move their language version (version comment or SDK constraint minimum) to X.Y+2.

See [changes behind experiment flags](experimental-flags.md) for the flag format, and
[experimental flags](../Experimental-Flags.md) for retiring flags.

### Flags are global across user libraries

A flag moves *all* user libraries on the in-progress version to the experimental language, including those in
every package you depend on. Raya supports programs that mix libraries on several *shipped* versions with *one*
in-progress language (plain or experimental).

It does *not* support programs that mix different experimental languages: what it would mean for an
"X.Y+1 with b" library to extend a generic class from an "X.Y+1 with a" library is not defined. If you don't want
a library affected by an experiment, keep it off the in-progress version.

### Core libraries

Experiment flags are one way to move a library to an experimental language, but not the only one. The core
libraries can use in-progress features without users passing any flag; the tools know to treat them that way.
They still have to select the right version *number*, since there is no "shipped version with an experiment".

## When an experiment ships

When an experiment finally ships in release X.Y+N:

- **A package with a constraint like `>=X.Y+N.0-dev.0 <X.Y+N.0`** raises the maximum to include X.Y+N.0 after
  checking that it works with the release. This is the safe choice, since features behind flags can change
  until they ship.
- **A package with a constraint like `>=X.Y+N.0-dev.0 <X+1.0.0`** has nothing to do: it is already on language
  X.Y+N, which now has the feature on by default. Such a wide constraint is only reasonable when the author is
  sure the feature didn't change before it shipped.
- **A package with a lower minimum** stays on its older language version and keeps working as before.
