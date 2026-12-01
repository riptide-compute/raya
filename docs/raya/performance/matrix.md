# Matrix maths on the CPU's matrix unit

Matrix multiplication is at the centre of machine learning, similarity search,
graphics and simulation, and it is expensive: multiplying two n × n matrices
takes n³ multiply-adds, a billion for n = 1,024. Recent Apple CPUs have a
dedicated matrix unit for this work, programmed through Arm's Scalable Matrix
Extension (SME). It computes outer products into large tile registers (ZA), far
faster than ordinary scalar or NEON code.

Raya's runtime contains matrix-multiply kernels for that unit and exports them
as plain C functions. Raya code calls them directly through `raya:ffi`, passing
typed lists by address: no copies, no handles, no extra library to install.
Where the CPU has no SME, the same functions run a portable loop and give the
same integer results.

## Why not write the loops yourself

Plain triple loops are the slowest way to multiply matrices in any language.
Raya's AOT compiler hands plain byte-matrix triple loops to a kernel tuned for
the CPU ([Integer loops, faster than C](integer-vectorization.md)), but not
float32, float64 or int16 ones (see [SIMD](simd.md)). The benchmark notes for Raya versus C
(Apple M5 Pro, 18 cores, 48 GB, macOS 27.2.1; every program built with
`raya compile exe`; C with Apple clang 21.0.0 `-O3 -mcpu=native`; 15
interleaved runs, median, 1-minute load below 4.5) measured, for 1024³:

| case | Raya plain loops | C loops (i-k-j order, auto-vectorised by clang) | Raya kernel, 1 thread |
|---|---|---|---|
| f32 | 547 ms | 63.0 ms | 1.71 ms |
| f64 | 563 ms | 123 ms | 5.42 ms |
| int8 → int32 | 629 ms | 42.9 ms | 0.887 ms |

The kernel column uses the typed kernels in `main` described under
[Coming next](#coming-next-typed-kernels-in-main); the plain-loop column is
ordinary Raya code.

## The API

The Raya VM exports four functions (SP-019):

| symbol | inputs | result | exact? |
|---|---|---|---|
| `raya_matmul_f32` | float32 | float32 | rounded, like any float GEMM |
| `raya_matmul_i8` | int8 | int32 | exact for k < 2^17 |
| `raya_matmul_i16` | int16 | int64 | exact for k < 2^33 |
| `raya_matrix_features` | – | int32 bit set | – |

Each `raya_matmul_*` takes `(a, b, c, m, n, k, bRows)` and computes
**C = A · op(B)**, every matrix stored row-major:

- `a` points to A, `m` rows × `k` columns;
- `c` points to C, `m` × `n`, which is overwritten;
- `bRows = 0`: `b` is an ordinary `k` × `n` matrix, so C = A · B;
- `bRows = 1`: `b` holds the `n` columns of the product as rows (`n` × `k`), so
  C = A · Bᵀ. Every entry of C is then the dot product of a row of A with a row
  of B. Passing A as B gives the Gram matrix A · Aᵀ: all pairwise dot products.

**Why the integer results are exact.** An int8 × int8 product is at most
(-128)² = 2^14 in size, so a sum of fewer than 2^17 of them stays below 2^31
and fits in int32. An int16 × int16 product is at most 2^30, so fewer than
2^33 of them stay below 2^63 and fit in int64. Nothing is rounded, on the
matrix unit or on the portable path.

`raya_matrix_features()` returns which element types run on the matrix unit
on the current CPU: bit 0 float32, bit 1 int8, bit 2 int16 → int64.

### Binding and calling it

Declare each function once with a leaf `@Native` binding. Leaf calls are the
cheapest FFI calls: the VM sets up no handles for them. Typed lists have an
`.address` getter for exactly this use: you pass the list itself, and the
native code reads and writes its memory in place.

<!-- run: raya run -->
```raya
import 'raya:ffi';
import 'raya:typed_data';

// The four C functions the Raya VM exports. Leaf calls: no handles, no copies.
@Native<Int32 Function()>(symbol: 'raya_matrix_features', isLeaf: true)
external int matrixFeatures();

@Native<Void Function(Pointer<Float>, Pointer<Float>, Pointer<Float>, Int64, Int64, Int64, Int64)>(
    symbol: 'raya_matmul_f32', isLeaf: true)
external void matmulF32(Pointer<Float> a, Pointer<Float> b, Pointer<Float> c, int m, int n, int k, int bRows);

@Native<Void Function(Pointer<Int8>, Pointer<Int8>, Pointer<Int32>, Int64, Int64, Int64, Int64)>(
    symbol: 'raya_matmul_i8', isLeaf: true)
external void matmulI8(Pointer<Int8> a, Pointer<Int8> b, Pointer<Int32> c, int m, int n, int k, int bRows);

@Native<Void Function(Pointer<Int16>, Pointer<Int16>, Pointer<Int64>, Int64, Int64, Int64, Int64)>(
    symbol: 'raya_matmul_i16', isLeaf: true)
external void matmulI16(Pointer<Int16> a, Pointer<Int16> b, Pointer<Int64> c, int m, int n, int k, int bRows);

void main() {
  final f = matrixFeatures();
  print('matrix unit: f32 ${f & 1 != 0}, int8 ${f & 2 != 0}, int16 ${f & 4 != 0}');

  // A is 2 x 3, B is 3 x 2 (an ordinary k x n matrix, so bRows = 0).
  const m = 2, n = 2, k = 3;
  final a = Int8List.fromList([1, 2, 3, 4, 5, 6]);
  final b = Int8List.fromList([7, 8, 9, 10, 11, 12]);
  final c = Int32List(m * n);
  matmulI8(a.address, b.address, c.address, m, n, k, 0);
  print('int8 A·B   = $c');

  // The Gram matrix A·Aᵀ: pass A as B with bRows = 1 (B holds C's columns as rows).
  final g = Int32List(m * m);
  matmulI8(a.address, a.address, g.address, m, m, k, 1);
  print('int8 A·Aᵀ  = $g');

  // int16 inputs, int64 results: the extreme value squared k times, exact.
  final w = Int16List.fromList([-32768, -32768, -32768]);
  final big = Int64List(1);
  matmulI16(w.address, w.address, big.address, 1, 1, 3, 1);
  print('int16 dot  = ${big[0]} (expected ${3 * 32768 * 32768})');

  // float32: rounded like any float GEMM.
  final fa = Float32List.fromList([0.5, 0.25, 2, 4]);
  final fc = Float32List(4);
  matmulF32(fa.address, fa.address, fc.address, 2, 2, 2, 0);
  print('f32 A·A    = $fc');
}
```

Output on an Apple M1 Pro:

```
matrix unit: f32 false, int8 false, int16 false
int8 A·B   = [58, 64, 139, 154]
int8 A·Aᵀ  = [14, 32, 32, 77]
int16 dot  = 3221225472 (expected 3221225472)
f32 A·A    = [0.75, 1.125, 9.0, 16.5]
```

The same program compiled with `raya compile exe` prints the same lines. The
first line says this CPU has no matrix unit Raya can use (M1 to M3 have no
SME), so every call ran on the portable path. On an M4, M5 or A18 the first
line reports `true` for the types the CPU supports; the integer lines are
identical either way.

The int16 result, 3,221,225,472, does not fit in 32 bits. That is why int16
inputs produce int64 results.

## Where the work runs

- **Apple arm64 with SME** (M4, M5, A18 and later): the operands are packed
  into k-major panels and the product runs in streaming mode as outer products
  into the ZA tiles (FMOPA for float32 and SMOPA for int8 on 2 × 2 ZA32 tiles;
  SMOPA int16 → int64 on 2 × 4 ZA64 tiles, which needs FEAT_SME_I16I64), with
  predicated stores at the edges.
- **Everywhere else** (Apple CPUs without SME, Linux, Android), and whenever the
  environment variable `RAYA_MATRIX_PORTABLE=1` is set: a portable loop. Integer
  results are bit-identical to the matrix unit's. Float32 results are within
  the rounding bound of a k-term sum and can differ from the SME result in the
  last bits, as any two float GEMMs can.

Linux and Android use the portable path even on arm64, because the Android NDK
runtime lacks a helper that clang's streaming-mode code calls.

Raya's kernels target SME only; on M1 to M3 the portable path runs. On the M1
Pro used to check this page, under heavy load (1-minute load average 22), a
512³ int8 multiply took about 90 ms through `raya_matmul_i8` and about 137 ms
as a plain Raya triple loop, both in an AOT build, with identical results.
Treat the portable loop as a correctness fallback, not a fast path.

## Measured

On an Apple M5 Pro, RAYA_PATCHES.md records for an all-pairs Gram matrix of
4,096 vectors × 128 on one thread, at load about 20: float32 1.30 TFLOPS,
int8 → int32 2.20 TOPS (exact), int16 → int64 1.37 TOPS (exact). The portable
loop is 180–336 times slower.

The benchmark notes for Raya versus C measured the typed kernels in `main`
against Apple's Accelerate BLAS and against C loops (setup as above; time per
multiply after one warm-up, mean of 20 calls at 1024 and 5 at 2048 per run;
"default threads" lets each side choose its thread count, "1 thread" pins Raya
with `RAYA_MATRIX_THREADS=1` and Accelerate with `VECLIB_MAXIMUM_THREADS=1`;
ratios above 1 mean Raya is faster):

| case | Raya kernel | C + Accelerate | C loops | Raya vs Accelerate (95% CI) | Raya vs C loops (95% CI) |
|---|---|---|---|---|---|
| f32 1024³, default threads | 1.18 ms | 1.62 ms | – | 1.38× (1.05–1.51) | – |
| f32 1024³, 1 thread each | 1.71 ms | 2.21 ms | 63.0 ms | 1.29× (1.12–1.36) | 37× |
| f32 2048³, default threads | 8.66 ms | 7.33 ms | – | 0.85× (0.82–0.87), loss | – |
| f32 2048³, 1 thread each | 12.9 ms | 10.7 ms | – | 0.83× (0.79–0.85), loss | – |
| f64 1024³, default threads | 4.00 ms | 3.60 ms | – | 0.90× (0.89–0.92), loss | – |
| f64 1024³, 1 thread each | 5.42 ms | 13.6 ms | 123 ms | 2.52× (2.32–2.63) | 23× |
| f64 2048³, default threads | 25.8 ms | 27.2 ms | – | 1.06× (1.04–1.08) | – |
| f64 2048³, 1 thread each | 39.6 ms | 40.0 ms | – | 1.01× (1.00–1.02), tie | – |
| int8→int32 1024³, default threads | 0.632 ms | no int8 GEMM | 42.9 ms | – | 68× (66–69) |
| int8→int32 1024³, 1 thread each | 0.887 ms | – | 42.9 ms | – | 48× (48–49) |
| int8→int32 2048³, default threads | 3.99 ms | no int8 GEMM | 337 ms | – | 84× (83–85) |
| int8→int32 2048³, 1 thread each | 5.79 ms | – | 337 ms | – | 58× (58–59) |

At 1024 the outputs were also compared element by element: int8 had 0 of
1,048,576 results different from the C loops, and float32 and float64 were
bit-identical across the Raya kernel, Accelerate and the C loops. Accelerate is
faster for float32 at 2048³ and for float64 at 1024³ with default threads. The
clearest case for the kernels is exact int8, which Accelerate does not offer.

## Coming next: typed kernels in `main`

The SDK 0.0.1 used to check this page exports only the four functions above.
`main` goes further, and these are not in a released SDK yet: the matrix
kernels are written in Raya (`tools/raya_matrix_gen/matrix_gen.ray` emits them
as LLVM IR, which the SDK's own clang turns into
`runtime/vm/raya_matrix_kernels_apple_arm64.S`), with a portable fallback for
each mode, and they use all cores. Each has the same
`(a, b, c, m, n, k, bRows)` signature:

| kind | symbols (`raya_matmul_…`) |
|---|---|
| 8-bit integers → int32, exact | `s8s8_i32`, `u8u8_i32`, `s8u8_i32`, `u8s8_i32` |
| 16-bit integers → int32 | `s16s16_i32`, `u16u16_i32` |
| 16-bit integers → int64, exact | `s16s16_i64`, `u16u16_i64`, `s16u16_i64`, `u16s16_i64` |
| 32- and 64-bit integers → int64, built from int16 pieces | `s32s32_i64`, `s64s64_i64` (exact whenever the result fits in int64) |
| floating point | `f32_f32`, `f64_f64`, `f16_f32`, `bf16_f32`, `f16_f16`, `bf16_bf16` |
| binary | `b32_i32` |

`raya_matrix_modes()` returns one bit per mode that runs on the matrix unit
on the current CPU, and `RAYA_MATRIX_THREADS=<n>` sets the thread count (by
default two per CPU cluster, since each cluster has its own matrix unit; 1 to
16). The original `raya_matmul_f32`, `raya_matmul_i8` and `raya_matmul_i16`
remain.

## Further reading

- [Exact maths](../exact-maths.md): the all-pairs 45° test is a Gram matrix of
  small integers.
- [SIMD](simd.md): int8 dot products for code that isn't a full matrix product.
- [Making Raya code fast](index.md)
