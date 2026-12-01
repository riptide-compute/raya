# Raya vs C and C++: every benchmark

This page has every row we measured, the wins and the losses, and how each was measured. The
[README](../README.md) shows the highlights. The benchmark programs are in [`benchmarks/raya_vs_c`](../benchmarks/raya_vs_c).

## Setup

- Apple M5 Pro (18 cores, 48 GB), macOS 27.2.1, measured November 23, 2026.
- Raya: a `main` build of November 22, 2026 (before 0.4.0), every program built with `raya compile exe` (AOT).
- C: Apple clang 21.0.0, `-O3 -mcpu=native`. C++: the same clang++, `-O3 -mcpu=native -std=c++20`.
- Each program times only its kernel (monotonic clock) and prints a `CHECK` line; start-up is timed separately (mean of
  20 launches per sample). Matrix calls: 1 warm-up, then the mean of 20 calls (1024) or 5 calls (2048) per sample.
- 15 runs per variant, the variants of a benchmark interleaved in a fresh shuffled order every round, each run started
  only while the machine's 1-minute load was below 4.5. Tables show the median and a bootstrap 95% confidence interval
  (10,000 resamples). **Ratio = other ÷ Raya: above 1 means Raya is faster.**
- Correctness: integer outputs are bit-exact across all three languages (a 64-bit hash of the full output). Float outputs
  agree to 9 printed decimals (n-body, spectral-norm) or 7 significant digits (matrix checksums). At 1024 the matrix
  outputs were also compared element by element: int8 has 0 of 1,048,576 results different; f32 and f64 are
  bit-identical across Raya's kernel, Apple's Accelerate and the C loops.

## Classic benchmarks (one thread unless stated)

| benchmark | Raya | C | C++ | C ÷ Raya (95% CI) | C++ ÷ Raya (95% CI) | correct | load max |
|---|---|---|---|---|---|---|---|
| n-body, 10M steps | 332 ms | 212 | 212 | **0.64×** (0.64–0.64) loss | 0.64× (0.64–0.64) loss | equal | 4.06 |
| spectral-norm, n = 3000 | 221 ms | 276 | 276 | **1.25×** (1.25–1.25) win | 1.25× (1.25–1.26) win | equal | 4.32 |
| binary-trees, depth 18 | 403 ms | 620 | 794 | **1.54×** (1.52–1.56) win | 1.97× (1.94–1.99) win | bit-exact | 4.22 |
| fannkuch-redux, n = 10 | 150 ms | 159 | 132 | **1.06×** (1.06–1.07) win | 0.88× (0.88–0.89) loss | bit-exact | 3.92 |
| mandelbrot 4000² | 786 ms | 404 | 410 | **0.51×** (0.51–0.51) loss | 0.52× (0.52–0.52) loss | bit-exact | 3.99 |
| JSON parse + walk, 20.9 MB | 159 ms | 108 | 99.0 | **0.68×** (0.64–0.69) loss | 0.62× (0.61–0.63) loss | equal | 4.18 |
| string building, 97 MB | 259 ms | 46.7 | 63.3 | **0.18×** (0.17–0.18) loss | 0.24× (0.24–0.25) loss | bit-exact | 4.18 |
| hash map, 2M keys / 8M ops | 304 ms | 117 | 402 | **0.38×** (0.36–0.40) loss | 1.32× (1.21–1.38) win | equal | 4.40 |
| parallel mandelbrot 8000², 8 workers | 403 ms | 240 | 241 | **0.60×** (0.59–0.60) loss | 0.60× (0.59–0.60) loss | bit-exact | 4.44 |
| start-up, hello world | 9.30 ms | 1.16 | 1.20 | **0.12×** (0.12–0.13) loss | 0.13× (0.13–0.13) loss | ok | 4.44 |
| executable size, hello | 5,852,816 B | 33,432 B | 35,912 B | 175× larger | 163× larger | – | – |

Score vs C: 3 wins (spectral-norm, binary-trees, fannkuch by 6%) and 7 losses. Score vs C++: 3 wins (spectral-norm,
binary-trees, hash map vs `std::unordered_map`) and 7 losses.

Notes on what each side ran:
- binary-trees: C uses malloc/free per node and C++ uses `std::unique_ptr`. Raya uses its garbage collector. A C version
  with an arena or pool allocator would very likely win; it wasn't measured.
- JSON: C and C++ use hand-written recursive-descent parsers, because neither standard library has JSON and nothing
  can be installed. Raya uses the standard `jsonDecode`.
- Hash map: C is a hand-written open-addressing table, C++ is `std::unordered_map` (no reserve), and Raya is the
  standard insertion-ordered `Map`.
- Parallel: Raya isolates share no memory, so each returns its rows (no copy on return) and the main isolate copies
  them into the bitmap. That copy is timed. C/C++ threads write one shared buffer.

## Matrix multiply

Raya's numbers are its runtime's matrix kernels called from ordinary Raya code; time per multiply. The kernels use
the matrix unit on Apple silicon; on other CPUs the benchmarks compare the plain-loop versions
([`benchmarks/raya_vs_c`](../benchmarks/raya_vs_c/README.md)).

| case | Raya kernel | C + Accelerate | C loops | C++ loops | Raya vs Accelerate (CI) | Raya vs C loops (CI) | load max |
|---|---|---|---|---|---|---|---|
| f32 1024³, default threads | 1.18 ms | 1.62 | – | – | **1.38×** (1.05–1.51) win | – | 4.44 |
| f32 1024³, 1 thread each | 1.71 | 2.21 | 63.0 | 61.2 | **1.29×** (1.12–1.36) win | 37× win | 4.46 |
| f32 2048³, default threads | 8.66 | 7.33 | – | – | **0.85×** (0.82–0.87) **loss** | – | 4.45 |
| f32 2048³, 1 thread each | 12.9 | 10.7 | – | – | **0.83×** (0.79–0.85) **loss** | – | 4.48 |
| f64 1024³, default threads | 4.00 | 3.60 | – | – | **0.90×** (0.89–0.92) **loss** | – | 4.28 |
| f64 1024³, 1 thread each | 5.42 | 13.6 | 123 | 121 | **2.52×** (2.32–2.63) win | 23× win | 4.28 |
| f64 2048³, default threads | 25.8 | 27.2 | – | – | 1.06× (1.04–1.08) win (small) | – | 4.30 |
| f64 2048³, 1 thread each | 39.6 | 40.0 | – | – | 1.01× (1.00–1.02) tie | – | 4.30 |
| int8→int32 1024³, default threads | 0.632 | no int8 GEMM | 42.9 | 42.0 | – | **68×** (66–69) | 4.46 |
| int8→int32 1024³, 1 thread each | 0.887 | – | 42.9 | 42.0 | – | **48×** (48–49) | 4.46 |
| int8→int32 2048³, default threads | 3.99 | no int8 GEMM | 337 | 336 | – | **84×** (83–85) | 4.48 |
| int8→int32 2048³, 1 thread each | 5.79 | – | 337 | 336 | – | **58×** (58–59) | 4.48 |
| Raya plain loops vs C loops, f32 1024³ | 547 ms | – | 63.0 | 61.2 | – | **0.12×** loss | 4.46 |
| Raya plain loops vs C loops, f64 1024³ | 563 ms | – | 123 | 121 | – | **0.22×** loss | 4.39 |
| Raya plain loops vs C loops, i8 1024³ | 629 ms | – | 42.9 | 42.0 | – | **0.07×** loss | 4.46 |

"Default threads" means each side picks its own: Raya's kernel uses its own count, and Accelerate picks its own.
"1 thread" pins Raya (`RAYA_MATRIX_THREADS=1`) and Accelerate (`VECLIB_MAXIMUM_THREADS=1`). C/C++ loops are always
1 thread (i-k-j order, auto-vectorized by clang).

## Exact geometry

All pairs of 4,000 integer 3D vectors in [-20, 20]³ (8.0 million pairs): how many are within 45° of each other?

| variant | median (95% CI) | result | vs Raya exact | load max |
|---|---|---|---|---|
| Raya, exact integers (squared lengths, no sqrt) | 36.0 ms (35.9–36.2) | 1,179,183 (exact) | – | 4.46 |
| C, sqrt + acos | 59.9 ms (59.6–60.1) | 1,179,023: **misses 160** pairs at exactly 45° | Raya **1.66×** faster (1.65–1.67) | 4.46 |
| C++, std::sqrt + std::acos | 60.4 ms (60.3–60.6) | 1,179,023 (misses 160) | Raya **1.68×** faster (1.67–1.69) | 4.46 |
| C, same exact integer test | 29.5 ms (29.4–29.7) | 1,179,183 | C **1.22×** faster than Raya (loss) | 4.46 |
| C++, same exact integer test | 24.2 ms (24.2–24.3) | 1,179,183 | C++ **1.49×** faster than Raya (loss) | 4.46 |
| Raya, sqrt + acos | 111 ms (110–112) | 1,179,023 (misses 160) | C trig 1.86× faster than Raya trig | 4.46 |

## Reading the results

- **Scalar code:** Raya wins 3 of the 10 classic benchmarks against C (binary-trees 1.54×, spectral-norm 1.25×,
  fannkuch 1.06×) and 3 against C++ (binary-trees 1.97×, spectral-norm 1.25×, hash map 1.32× over
  `std::unordered_map`). C is ahead on n-body, mandelbrot, JSON, parallel mandelbrot, hash maps, string building and
  start-up, and a Raya hello-world executable is 5.9 MB against 33 KB for C. Raya's plain loops aren't auto-vectorized
  yet, which is why a hand-written matrix loop is slower than the same loop in C.
- **What Raya ships:** the big wins come from what's built into Raya. Its matrix kernels give exact int8 matrix
  multiply 48–84× faster than vectorized C loops (Apple's Accelerate has no int8 multiply), and float32 1024³ 1.3–1.4×
  faster than Accelerate, bit for bit. Accelerate is ahead at float32 2048³ and float64 1024³ with default threads;
  float64 2048³ is a tie.
- **Exact geometry:** the exact whole-number test is 1.66× faster than C's usual `sqrt` + `acos` and gets 160 boundary
  pairs right that the floating-point version gets wrong. That's the formula, not the compiler: C running the same
  integer test is 1.22× faster than Raya.

We publish every row, the losses included, because you can run every one yourself: the programs and the scripts
that build, run and analyse them are in [`benchmarks/raya_vs_c`](../benchmarks/raya_vs_c/README.md).
