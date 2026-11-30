# Parallel compilation

> **Status:** in `main` and in the 0.0.1 SDK (patch SP-015 in [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)).
> On by default (up to 4 workers) in `raya compile exe` and `raya compile aot-snapshot`.

`raya compile exe` spends most of its time in the AOT compiler, which in upstream Dart compiles one
function at a time on one core. Raya's AOT compiler can use several threads. This page explains what runs
in parallel, how to choose the number of threads, and what to expect, which on a busy machine may be
nothing.

- [How to set it](#how-to-set-it)
- [What runs in parallel](#what-runs-in-parallel)
- [What to expect](#what-to-expect)
- [When to turn it down](#when-to-turn-it-down)

## How to set it

| Way | Example |
|---|---|
| Compiler flag | `raya compile exe --extra-gen-snapshot-options=--parallel-aot-workers=4 bin/main.ray -o main` |
| Environment variable | `RAYA_AOT_WORKERS=4 raya compile exe bin/main.ray -o main` |
| Neither | Under GNU make with a jobserver: the free job slots. Otherwise: the number of cores, at most 4. |

`--parallel-aot-workers=1` is upstream's sequential compiler, unchanged.

Inside `make -jN`, the compiler takes free job slots from make's jobserver while its workers run, so a
parallel build doesn't oversubscribe the machine. This needs make 4.4 or later, which passes the jobserver
as a named pipe (`--jobserver-auth=fifo:PATH`); with an older make the compiler runs sequentially.

## What runs in parallel

The AOT compiler keeps a worklist of functions to compile, and the order in which it compiles them
affects the output (later functions see what was learned from earlier ones, for example for inlining).
To keep the output the same for every thread count, Raya keeps that order:

1. Worker threads take functions that are waiting on the worklist and, speculatively, build their flow
   graphs and run the optimization passes.
2. The main thread walks the worklist in the usual order. For each function, if a worker has finished it
   and nothing it read has changed since, the worker generates its code; otherwise the main thread compiles
   it itself.
3. A speculation may only create and write its own objects. If it would change anything shared, it is
   abandoned and the main thread does that function.

The patch's guarding test checks that the snapshot is the same at 1, 2, 4 and 8 workers, with the
environment variable, under frequent garbage collection, and with every function recompiled and checked.

## What to expect

The main thread still does the ordered part of the work, and it waits for each function's turn, so it
stays the bottleneck. More threads mostly mean more CPU time, not less wall time. The measurements the
patch records, on an 18-core Apple M5 Pro that was also running other work (median of 4 interleaved runs):

| Program | 1 worker | 4 workers | 8 workers | 18 workers |
|---|---|---|---|---|
| The Raya to JS compiler, wall time | 8.7 s | 8.36 s | 9.00 s | 8.31 s |
| The Raya to JS compiler, CPU time | 8.9 s | 11.7 s | 13.3 s | 15.0 s |
| A large Flutter app's release build, wall time | 5.25 s | 4.89 s | 5.24 s | 4.92 s |
| `pkg/kernel/bin/dump`, wall time | 0.95 s | 0.92 s | 0.91 s | 0.96 s |

At best about 7% faster. With 18 workers on the Raya to JS compiler the main thread still compiled about a quarter of the
35,510 functions itself, because no worker had started them. That is why the default stops at 4.

Checked again for this page with the 0.0.1 SDK, compiling the Raya to JS compiler (`raya compile js`'s own source) with `raya compile exe` on a 10-core
Apple M1 Pro that was heavily loaded (load average 18 to 36):

| Run | 1 worker | 4 workers | 8 workers | default |
|---|---|---|---|---|
| 1 | 33.2 s | 46.1 s | 47.1 s | |
| 2 | 38.6 s | 40.3 s | 77.7 s | 39.5 s |

On a machine with no free cores, extra threads only compete with each other and with everything else,
and the sequential compiler was fastest. These times include the front end, which doesn't run in
parallel.

## When to turn it down

- **Busy machines and CI runners** with few free cores: `RAYA_AOT_WORKERS=1`.
- **Many compiles at once** (a build system compiling several programs): use make's jobserver, or set
  `RAYA_AOT_WORKERS=1` and let the build system run compiles in parallel instead. Whole compiles in
  parallel use cores far better than threads inside one compile.
- **Reproducing a compiler problem**: `--parallel-aot-workers=1` rules the parallel compiler out.

For one large program on an idle machine with spare cores, the default is fine.

## See also

- [Experiments and VM flags](../tools/experiments.md#parallel-aot-compilation)
- [`raya compile`](../tools/cli.md#raya-compile)
