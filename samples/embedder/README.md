# Embedding the Raya VM

Examples of embedding the Raya VM and running Raya code from C++ programs.

All examples can run either AOT or Kernel snapshots, depending on
which shared library variant they depend on.

Snapshot formats change between versions, so the snapshot must come from the same
checkout as the embedder. Build both from this repository; see
[Building](../../docs/Building.md).

## `run_main.cc`

This is the simplest example, which just calls a `main` function from a given AOT/Kernel
snapshot. It does not handle isolate messages, so it cannot run Raya
programs with async functions.

To run the example with a Kernel snapshot:

```sh
./tools/build.py --mode=release samples/embedder:run_main_kernel && \
  out/ReleaseX64/run_main_kernel out/ReleaseX64/gen/hello_kernel.dart.snapshot.
```

To run the example with an AOT snapshot:

```sh
./tools/build.py --mode=release samples/embedder:run_main_aot && \
  out/ReleaseX64/run_main_aot out/ReleaseX64/hello_aot.snapshot.
```

## `run_two_programs.cc`

This example calls a function from one Raya snapshot and then passes
the returned string to another Raya snapshot.

## `run_timer.cc`

Demonstrates running an isolate event loop in a separate thread.

## `run_timer_async.cc`

Demonstrates a custom message scheduler using `std::async`.
