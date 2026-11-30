# Changes behind experiment flags

## Why flags

Every Raya release ships from `main`, and `main` only moves when every test passes. So `main` must stay
releasable at all times, and it must be clear which features are complete and supported. At the same time we
need to land features that are not finished yet, to:

- build a feature that spans several components (front end, analyzer, VM, web compilers, tools);
- run automated tests before the feature is complete;
- let users and application developers try a feature early.

## The rule

Features in progress go behind experiment flags. Changes to a feature behind a flag are not breaking changes,
even if the flag was in a released SDK, and such a feature can be changed or removed at any time.

These must be developed behind a flag (when possible):

- all breaking changes;
- all language changes.

Consider a flag as well when:

- landing a large, user-visible change that will be in an intermediate state for several weeks or releases;
- making a change that could hurt performance significantly for a while.

Raya's own language features follow this: data classes (`raya-data-classes`) and const functions
(`raya-const-functions`) are behind flags. Each is a Raya patch in [RAYA_PATCHES.md](../../RAYA_PATCHES.md) with
its guarding test.

## Details

### Flags for command-line tools

A flag is one or more lower-case words joined by dashes. Raya's own flags start with `raya-`. The single source
of truth is [`tools/experimental_features.yaml`](../../tools/experimental_features.yaml); the tools' flag code is
generated from it (`raya tools/generate_experimental_flags.ray`), so every tool can query the same flags.

Flags are passed with `--enable-experiment`, after the command name. Pass several by repeating the option or by
separating them with commas:

```
raya run --enable-experiment=raya-data-classes bin/main.ray
raya run --enable-experiment=raya-data-classes,raya-const-functions bin/main.ray
raya run --enable-experiment raya-data-classes --enable-experiment raya-const-functions bin/main.ray
```

If a tool is given a flag it doesn't recognize (for example a retired one), it must say so on stderr and keep
running, not fail:

```
Unknown experiment flag 'better-mixins'.
```

### Flags in editors and IDEs

Editors that run Raya tools must support these flags generically, so no UI change is needed when a flag is
added or removed:

- Experiments that affect analysis are turned on in `analysis_options.yaml` under one `enable-experiment:` key:

  ```yaml
  analyzer:
    enable-experiment:
      - raya-data-classes
      - raya-const-functions
  ```

- Experiments that affect running are turned on in the editor's run configuration, by passing the same
  `--enable-experiment` option as on the command line.

For using experiments (rather than adding them), see [experiments](../raya/tools/experiments.md) in the Raya
documentation. For retiring a flag, see [experimental flags](../Experimental-Flags.md).
