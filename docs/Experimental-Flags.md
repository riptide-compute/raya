# Experimental flags

_This page is for people working on Raya itself. To **use** experiment flags, see
[experiments](raya/tools/experiments.md) in the Raya documentation._

New features are often controlled by a flag while they are developed. They are off by default during
development and turned on by default once there is enough evidence that the feature is ready.

Experiment flags are defined in [`tools/experimental_features.yaml`](../tools/experimental_features.yaml).
Raya's own experiments are the `raya-` entries there (for example `raya-data-classes` and
`raya-const-functions`). [Changes behind experiment flags](process/experimental-flags.md) describes the flag
format and how tools accept the flags.

Once a feature is turned on by default in a release, the flag is retired.

## When are flags retired?

Retire a flag once the feature has been on by default for a full release and has not caused significant
issues:

1. The feature is developed behind a flag.
2. The flag is turned on by default in release _n_.
3. The flag is retired in release _n+1_.

A feature is usually available behind its flag before it is released, but there are exceptions. Development
can span several releases, or be short enough that the experiment exists only between two releases.

## Retiring a flag

1. Clean up tests that use the flag.
2. Make sure non-test code doesn't rely on the flag.
3. Check that tests under `pkg/*` don't rely on the flag.
4. Set `expired: true` under the flag's entry in `tools/experimental_features.yaml`.
5. Regenerate the flag-handling code with `raya tools/generate_experimental_flags.ray`.
6. Note the change in [RAYA_PATCHES.md](../RAYA_PATCHES.md) if the flag belongs to a Raya patch.
