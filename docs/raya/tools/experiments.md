# Experiments and VM flags

Raya has two kinds of switches, and they go in different places:

- **Language experiments** change what a program may say (new syntax, new declarations). They are off
  until you turn them on with `--enable-experiment=<name>`, which goes **after** the command name
  (`raya run --enable-experiment=...`). Your code only means something different if you asked for it.
- **VM flags** change how the VM compiles code that is already valid: SIMD instructions, bounds-check
  removal, value classes, shared data. They go **before** the command name (`raya --no-raya-simd run`),
  because they belong to the VM, not to `run`. For a compiled executable they go to the AOT compiler
  through `--extra-gen-snapshot-options`.

Optimizations are on by default and give the same results when turned off; the flags to turn them off
exist so you can measure them and rule them out when you chase a bug.

Every flag and status on this page was checked with Raya SDK 0.0.1 (`raya --print-flags`) on macOS
(Apple silicon).

- [Language experiments](#language-experiments)
- [How to pass VM flags](#how-to-pass-vm-flags)
- [SIMD flags](#simd-flags)
- [Bounds-check flags](#bounds-check-flags)
- [Value-class and record flags](#value-class-and-record-flags)
- [Shared data](#shared-data)
- [Parallel AOT compilation](#parallel-aot-compilation)
- [Listing every flag](#listing-every-flag)

## Language experiments

| Experiment | What it adds | Status |
|---|---|---|
| `raya-data-classes` | [`data class`](../language/data-classes.md): `==`, `hashCode`, `toString`, `copyWith`, `toJson` and `fromJson` from the primary constructor | Works in the 0.0.1 SDK |
| `raya-const-functions` | [Const functions](../language/const-functions.md): functions marked `const` run at compile time | Merged into `main` after the 0.0.1 SDK. On 0.0.1: `Unknown experiment: raya-const-functions` |

Pass the experiment to every command that compiles or analyzes code:

<!-- run: raya run --enable-experiment=raya-data-classes -->
```raya
data class Size(final int width, final int height);

void main() {
  print(Size(3, 4) == Size(3, 4));
}
```

```text
true
```

```sh
raya run --enable-experiment=raya-data-classes bin/main.ray
raya test --enable-experiment=raya-data-classes
raya compile exe --enable-experiment=raya-data-classes bin/main.ray -o main
```

Turn it on for the analyzer (and so your IDE) in `analysis_options.yaml`:

```yaml
analyzer:
  enable-experiment:
    - raya-data-classes
```

Several experiments go in one flag, separated by commas: `--enable-experiment=a,b`.

An experiment the SDK doesn't know is an error, with exit code 254:

```sh
raya run --enable-experiment=raya-const-functions main.ray
```

```text
Unknown experiment: raya-const-functions
```

## How to pass VM flags

In `raya run` (JIT), put VM flags between `raya` and `run`:

```sh
raya --no-raya-simd run main.ray
raya --no-raya-simd main.ray            # the same: a file without `run`
```

After `run` they are rejected (`Could not find an option named "--no-raya-simd"`), and after the file
they become arguments to your program.

For `raya compile exe` and `raya compile aot-snapshot`, the optimizations happen in the AOT compiler
(gen_snapshot), so pass the flags there, separated by commas:

```sh
raya compile exe --extra-gen-snapshot-options=--no-raya-loop-versioning,--raya-simd-i8mm main.ray -o main
```

A flag name may use `-` or `_`: `--no-raya-simd` and `--no_raya_simd` are the same. A boolean flag is
turned off with `no-` in front of its name.

## SIMD flags

[SIMD on arm64](../performance/simd.md) explains what these do.

| Flag | Default | What it does |
|---|---|---|
| `raya_simd` | on | `@pragma('raya:simd')` intrinsics and shuffle fusion (arm64). Off: every intrinsic runs its Raya body. |
| `raya_simd_vectorize` | on | Vectorise element-wise typed-data loops (AOT, arm64). |
| `raya_simd_dotprod` | on | Int8 dot-product intrinsics (SDOT/UDOT, FEAT_DotProd: every Apple arm64 chip from A13 and M1). Off: their Raya bodies run. |
| `raya_simd_i8mm` | off | Int8 matrix multiply-accumulate intrinsics (SMMLA/UMMLA/USMMLA, FEAT_I8MM: Apple A15 and M2 onwards). Off by default because M1 and A14 lack it; their Raya bodies run instead. Turn it on only when every machine that runs the program has the feature. |
| `trace_raya_simd` | off | Print what the SIMD pass did with each intrinsic call. |

The results are the same with SIMD on or off; only the instructions differ:

<!-- run: raya --no-raya-simd run -->
```raya
import 'raya:typed_data';

void main() {
  final a = Float32x4(1, 2, 3, 4);
  final b = Float32x4(10, 20, 30, 40);
  final c = a * b + a.shuffle(Float32x4.wzyx);
  print([c.x, c.y, c.z, c.w]);
}
```

```text
[14.0, 43.0, 92.0, 161.0]
```

## Bounds-check flags

Every list access in Dart is checked against the list's length. In a hot loop those checks cost time.
These AOT passes remove the checks they can prove unnecessary, and keep an exact slow path so that an
out-of-range access still throws the same `RangeError` at the same point.

| Flag | Default | What it does |
|---|---|---|
| `raya_loop_versioning` | on | Clone a loop behind one bounds guard and drop the checks the guard proves (AOT). |
| `raya_loop_versioning_max_loops` | 4 | Most loops versioned per function. |
| `raya_loop_versioning_max_size` | 2000 | Most instructions cloned by loop versioning per function. |
| `raya_check_combining` | on | Replace bounds checks on `base + c` indices in one block by one guard, with an exact slow path (AOT). |
| `raya_small_loop_max_trips` | 64 | An innermost loop with no calls and at most this many (constant) iterations gets no interrupt check of its own; 0 turns this off (AOT). |
| `trace_raya_checks` | off | Print what loop versioning and check combining did. |

## Value-class and record flags

[Value classes](../language/value-classes.md), [records as values](../language/records-as-values.md) and
[allocation-free loops](../performance/allocation-free-loops.md) explain what these do.

| Flag | Default | What it does |
|---|---|---|
| `raya_value_phi_splitting` | on | Split values (value classes and records) carried around loops into one variable per field. |
| `raya_value_records` | on | Treat records as values (they have no identity) in that splitting. |
| `raya_value_max_rounds` | 4 | Rounds of splitting; values of values need one per level. |
| `raya_value_rematerialize` | on | Split values that escape too, and allocate them again where they escape. |
| `raya_value_sink_escapes` | on | Allocate a value at its escapes when the allocation's own path doesn't escape. |
| `raya_value_inline_carriers` | on | Always inline small functions that take or return a value class (AOT). |
| `raya_value_carrier_max_source` | 1500 | Source size limit, in characters, for that inlining. |
| `trace_raya_value` | off | Print the splitting and escape decisions. |

## Shared data

| Flag | Default | What it does |
|---|---|---|
| `experimental_shared_data` | off | Allow `@pragma('vm:shared')` fields and the `raya:concurrent` library: data shared between isolates. |

Upstream Dart allows this flag only on its dev and main channels; Raya allows it on every build. See
[Shared data](../language/shared-data.md), which also covers compiled executables.

```sh
raya --experimental-shared-data run main.ray
```

## Parallel AOT compilation

| Setting | Default | What it does |
|---|---|---|
| `--parallel-aot-workers=N` (AOT compiler flag) | see below | Compile with N threads. 1 is the sequential compiler. |
| `RAYA_AOT_WORKERS=N` (environment) | unset | The worker count when the flag isn't given. |

Without either, the compiler uses the free job slots of a GNU make jobserver if it runs under one, and
otherwise the number of cores, at most 4.

```sh
raya compile exe --extra-gen-snapshot-options=--parallel-aot-workers=1 bin/main.ray -o main
RAYA_AOT_WORKERS=2 raya compile exe bin/main.ray -o main
```

The compiled code is meant to be the same for every worker count; the patch's guarding test compares
the snapshots. [Parallel compilation](../performance/parallel-compilation.md)
covers when it helps and when it doesn't.

## Listing every flag

`--print-flags` lists every VM flag with its current value and description (about 290 of them; most come
from Dart). It needs a file to run:

```sh
raya --print-flags main.ray | grep -i raya
```

```text
enable_deprecated_wait_for: false (Enable deprecated raya:cli waitFor. This feature will be fully removed in Dart 3.4 release. See https://dartbug.com/52121.)
enable_ffi: true (Disable to make importing raya:ffi an error.)
enable_mirrors: true (Disable to make importing raya:mirrors an error.)
raya_check_combining: true (Raya: replace bounds checks on base+c indices in one block by one guard with an exact slow path (AOT).)
raya_loop_versioning: true (Raya: clone loops behind a bounds guard and drop the checks the guard proves (AOT).)
raya_loop_versioning_max_loops: 4 (Raya: most loops versioned per function.)
raya_loop_versioning_max_size: 2000 (Raya: most instructions cloned by loop versioning per function.)
raya_simd: true (Raya: @pragma('raya:simd') intrinsics and shuffle fusion (arm64).)
raya_simd_dotprod: true (Raya: int8 dot-product intrinsics (SDOT/UDOT, FEAT_DotProd: every Apple arm64 chip from A13 and M1). Off: their Raya bodies run.)
raya_simd_i8mm: false (Raya: int8 matrix multiply-accumulate intrinsics (SMMLA/UMMLA/USMMLA, FEAT_I8MM: Apple A15 and M2 onwards). Off by default because M1 and A14 lack it; their Raya bodies run instead.)
raya_simd_vectorize: true (Raya: vectorise element-wise typed-data loops (AOT, arm64).)
raya_small_loop_max_trips: 64 (Raya: an innermost call-free loop with at most this many (constant) iterations has no interrupt check of its own; 0 disables (AOT).)
raya_value_carrier_max_source: 1500 (Source size limit (characters) for --raya-value-inline-carriers.)
raya_value_inline_carriers: true (Always inline small functions that take or return a @pragma('raya:value') instance (AOT).)
raya_value_max_rounds: 4 (Rounds of phi splitting (values of values need one per level).)
raya_value_phi_splitting: true (Split phis of @pragma('raya:value') instances and records into field phis.)
raya_value_records: true (Treat records as values (they have no identity) in RayaValuePhiSplitting.)
raya_value_rematerialize: true (Split @pragma('raya:value') and record phis that escape, re-allocating the value where it escapes.)
raya_value_sink_escapes: true (Re-allocate @pragma('raya:value') instances and records at their escapes when the allocation's own path doesn't escape.)
trace_raya_checks: false (Raya: trace SP-006.)
trace_raya_simd: false (Raya: trace the RayaSimd pass.)
trace_raya_value: false (Trace @pragma('raya:value') phi splitting and escape sinking.)
trace_splorbird_patch: false (Raya (SP-013): print what Dart_SplorbirdApplyPatch did.)
```

Your program runs after the list. `trace_splorbird_patch` belongs to the embedder API for code push on
iOS, not to programs you run with `raya`. `experimental_shared_data` doesn't match `raya`; search for
`shared_data` to see it.
