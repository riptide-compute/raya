# Making Raya code fast

Raya's performance work is in the AOT compiler and the runtime, and most of it applies to code you
already write. This page says where the time goes in typical Raya programs, which feature addresses
each case, and how to measure.

- [First: measure the compiled program](#first-measure-the-compiled-program)
- [Where to look](#where-to-look)
- [The pages](#the-pages)
- [Honest limits](#honest-limits)

## First: measure the compiled program

`raya run` uses the JIT. It is for development: fast to start, debugger and hot reload attached. Most of
Raya's optimizations (values in registers, SIMD loops, bounds checks removed) happen only in the AOT
compiler. So measure with:

```sh
raya compile exe bin/main.ray -o main
./main
```

Time the part you care about with a `Stopwatch` inside the program, over enough work to take at least a few
hundred milliseconds, and run it several times. Start-up of a compiled Raya program is about 10 ms, so
timing a whole tiny program mostly measures start-up.

## Where to look

| Symptom | Likely cause | What to use |
|---|---|---|
| A numeric loop with small objects (vectors, points, complex numbers) is slow | One allocation per object per iteration | [Value classes or records](allocation-free-loops.md) |
| A loop over `Float32List`/`Float64List` does the same thing to every element | One element per instruction | [The auto-vectoriser and SIMD intrinsics](simd.md) |
| Work on pixels, audio, vectors of 4 floats, byte strings | Scalar code where one instruction could do 4 or 16 | [SIMD](simd.md) |
| Matrix multiply, Gram matrices, embeddings, int8 inference | Hand-written loops | [Matrix maths](matrix.md): the runtime's matrix kernels |
| Integer loop nests over bytes: dot products, polynomial or matrix products, FIR filters, 2-D convolutions | Scalar or 128-bit code | Nothing to do in AOT: [Integer loops, faster than C](integer-vectorization.md) |
| Geometric tests (angles, distances, collinearity) that need `sqrt` or `acos` | Floating point, slower and wrong at boundaries | [Exact maths](../exact-maths.md) |
| Indexing in hot loops | A bounds check on every access | Nothing to do: loop versioning removes the provable ones ([flags](../tools/experiments.md#bounds-check-flags)) |
| `raya compile exe` itself is slow | The AOT compiler | [Parallel compilation](parallel-compilation.md) |

## The pages

- [Allocation-free loops](allocation-free-loops.md): the same loop with an ordinary class, a value class
  and a record, 7 to 16 times apart, and the rules that keep a loop in the fast shape.
- [SIMD on arm64](simd.md): single NEON instructions for `Float32x4` and friends, `@pragma('raya:simd')`; `Float64x4` / `Float64x8` and `fma` on arm64 and x64
  intrinsics (fused multiply-add, dot products, int8 dot products, byte table lookup), and the AOT
  auto-vectoriser.
- [Matrix maths on the CPU's matrix unit](matrix.md): f32, f64 and exact int8/int16 matrix multiply from
  Raya, on Apple's SME matrix unit where the CPU has one.
- [Integer loops, faster than C](integer-vectorization.md): plain integer loop nests that the compiler
  hands to a kernel tuned for the CPU, measured against gcc and clang on five server CPUs.
- [Parallel compilation](parallel-compilation.md): how `raya compile exe` uses several threads, and why it
  often doesn't help.
- [Experiments and VM flags](../tools/experiments.md): every optimization flag, to turn things off when you
  measure.

## Honest limits

[Raya vs C and C++](../../benchmarks.md) has every benchmark we ran, wins and losses, with confidence
intervals. In short: Raya beats C on some benchmarks (binary-trees, spectral-norm, its matrix kernels
against vectorized C loops) and loses on others (n-body, mandelbrot, string building, hash maps, start-up
time, executable size). Plain scalar loops are not auto-vectorized except for element-wise typed-data loops, integer reductions and
the integer loop nests in [Integer loops, faster than C](integer-vectorization.md), so a hand-written numeric
loop can be slower than the same loop in C. Use the page
above that matches your problem, and measure.
