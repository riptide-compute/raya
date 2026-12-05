# SIMD on arm64 (and float64 vectors on x64)

A SIMD ("single instruction, multiple data") instruction does the same
operation on several numbers at once. An arm64 NEON register is 128 bits wide:
four 32-bit floats, four 32-bit integers, two 64-bit doubles, or sixteen bytes.
When your data has that shape (pixels, audio samples, 3D vectors, embedding
vectors, byte strings) one instruction can do the work of four or sixteen.

Raya exposes these registers as values: `Float32x4`, `Int32x4` and
`Float64x2`, stored in bulk in `Float32x4List`, `Int32x4List` and
`Float64x2List`. What Raya adds on arm64:

- every `Float32x4` / `Int32x4` / `Float64x2` operation becomes a **single
  NEON instruction**, including shuffles;
- **intrinsics**: you mark a method with `@pragma('raya:simd', '<op>')` and
  the compiler replaces calls to it with one instruction (fused multiply-add,
  horizontal sum, dot product, int8 dot products, byte table lookup, and more);
- an **auto-vectoriser** (AOT) that turns simple element-wise
  `Float32List`/`Float64List` loops into SIMD code by itself.

On other CPU architectures Raya keeps the upstream code, and an intrinsic
falls back to the method's own body, so the same source runs everywhere.

For float64 work there are also wider vectors, on arm64 **and x64**:
`Float64x4`, `Float64x8` and `Int64x2` / `Int64x4` / `Int64x8`, with an
explicit fused multiply-add. → [Float64 vectors](#float64-vectors-float64x4-float64x8-and-fma)

## Single instructions for the built-in operations

On arm64 Raya lowers the `Float32x4`, `Int32x4` and `Float64x2` operations to
one instruction each: shuffles and `shuffleMix` by ZIP/UZP/TRN/EXT/REV/DUP,
`select` by BSL, multiplies by a broadcast lane by FMUL-by-element, float
conversions by FCVTL/FCVTN, and sign masks by CMLT/ADDV. You don't change your
code for this; it applies to every program, in JIT and AOT.

## Intrinsics: `@pragma('raya:simd', ...)`

Some useful operations have no method in `raya:typed_data`, such as a
fused multiply-add or the sum of the four lanes. Raya lets you declare them
yourself, with a pragma that names the instruction:

- you write the method (usually as an extension member) with a normal Raya
  body that computes the result;
- the pragma `@pragma('raya:simd', 'f32x4.fma')` tells the compiler which
  instruction the method means;
- on arm64 the compiler replaces each call with that instruction; anywhere
  else (other architectures, `--no-raya-simd`, a compiler that ignores
  the pragma) the body runs.

Because the body is the fallback, it must compute the real result. A body
that only throws is not replaced: the compiler treats such a call as one that
always throws.

The parameter and return types must match the instruction. If they don't, or
the name is unknown, the call is left alone and the body runs; the trace (below)
says so.

### Example: a dot product with fused multiply-add

<!-- run: raya --trace-raya-simd run -->
```raya
import 'raya:typed_data';

extension Float32x4Ops on Float32x4 {
  /// a * b + c in every lane. On arm64 Raya emits one FMLA; elsewhere this
  /// body runs (it rounds twice, so the last bit can differ).
  @pragma('raya:simd', 'f32x4.fma')
  Float32x4 fma(Float32x4 b, Float32x4 c) =>
      Float32x4(x * b.x + c.x, y * b.y + c.y, z * b.z + c.z, w * b.w + c.w);

  /// The sum of the four lanes.
  @pragma('raya:simd', 'f32x4.sum')
  double sum() {
    final s = this + shuffle(Float32x4.yxwz);
    return (s + s.shuffle(Float32x4.zwxy)).x;
  }
}

/// Dot product of two Float32Lists whose length is a multiple of 4.
double dot(Float32List a, Float32List b) {
  final va = Float32x4List.view(a.buffer), vb = Float32x4List.view(b.buffer);
  var acc = Float32x4.zero();
  for (var i = 0; i < va.length; i++) {
    acc = va[i].fma(vb[i], acc);
  }
  return acc.sum();
}

void main() {
  const n = 1 << 16;
  final a = Float32List(n), b = Float32List(n);
  for (var i = 0; i < n; i++) {
    a[i] = (i % 7) * 0.5;
    b[i] = (i % 5) * 0.25;
  }
  var r = 0.0;
  for (var rep = 0; rep < 200; rep++) {
    r = dot(a, b); // repeated so the JIT optimizes dot()
  }
  print('dot = $r');
}
```

Output with `raya --trace-raya-simd run simd_dot.ray`:

```
RayaSimd: Function 'Float32x4Ops|fma': static. -> f32x4.fma
RayaSimd: Function 'Float32x4Ops|sum': static. -> f32x4.sum
RayaSimd: Function 'Float32x4Ops|fma': static. -> f32x4.fma
RayaSimd: Function 'Float32x4Ops|sum': static. -> f32x4.sum
dot = 49149.875
```

Each `->` line is one replacement (the JIT compiles `dot` more than once as it
learns, hence the repeat). `raya run simd_dot.ray` and
`raya --no-raya-simd run simd_dot.ray` both print `dot = 49149.875`. These
inputs are small multiples of 0.25, so every product and sum is exact and the
fused and unfused versions agree; with arbitrary data the fused version can
differ in the last bit, because it rounds once instead of twice.

VM flags such as `--trace-raya-simd` go **before** `run`:
`raya --trace-raya-simd run file.ray`. After `run` they are rejected.

### The intrinsics

The intrinsic names in the Raya SDK 0.0.1 used to check this page:

| type | intrinsics |
|---|---|
| `Float32x4` | `f32x4.fma`, `f32x4.sum`, `f32x4.dot`, `f32x4.minLane`, `f32x4.maxLane`, `f32x4.floor`, `f32x4.ceil`, `f32x4.truncate`, `f32x4.round`, `f32x4.toInt32x4Truncated` |
| `Float64x2` | `f64x2.fma`, `f64x2.sum`, `f64x2.dot`, `f64x2.floor`, `f64x2.ceil`, `f64x2.truncate`, `f64x2.round`, `f64x2.equal`, `f64x2.notEqual`, `f64x2.lessThan`, `f64x2.lessThanOrEqual`, `f64x2.greaterThan`, `f64x2.greaterThanOrEqual` |
| `Int32x4` | `i32x4.mul`, `i32x4.equal`, `i32x4.greaterThan`, `i32x4.shl`, `i32x4.shr`, `i32x4.sar`, `i32x4.selectF64`, `i32x4.toFloat32x4Value` |
| `Int32x4` as 16 bytes | `i32x4.sdot`, `i32x4.udot`, `i32x4.smmla`, `i32x4.ummla`, `i32x4.usmmla` (below) |
| `Int32x4` as 16 bytes, in `main` | `i32x4.tbl` (below) |

The Raya repository's guarding tests declare every one of them with a
reference body: `runtime/tests/vm/*/raya_simd_intrinsics_test.ray`,
`raya_simd_int8_test.ray` and `raya_simd_tbl_test.ray`. Copy the declaration
you need from there, so the signature matches.

## Int8 dot products

Quantised machine-learning models, similarity search over embeddings, and
image kernels work on 8-bit integers. arm64 has instructions that multiply
sixteen bytes by sixteen bytes and add the products into four 32-bit sums in
one step. Raya exposes them on `Int32x4` viewed as 16 bytes.

**Byte order.** Byte k of the vector is byte `k % 4` (little-endian) of lane
`k ~/ 4`. That is exactly how an `Int8List` or `Uint8List` view of the same
memory sees it, so you can fill bytes through a view and compute through an
`Int32x4List` view.

| intrinsic | what `acc.op(a, b)` computes | instruction | flag (default) |
|---|---|---|---|
| `i32x4.sdot` | each int32 lane of `acc` plus the dot product of its 4 signed bytes in `a` and `b` | SDOT | `--raya-simd-dotprod` (on) |
| `i32x4.udot` | the same with unsigned bytes | UDOT | `--raya-simd-dotprod` (on) |
| `i32x4.smmla` | `acc` as a 2 × 2 int32 matrix plus A·Bᵀ, for 2 × 8 signed byte matrices A and B | SMMLA | `--raya-simd-i8mm` (off) |
| `i32x4.ummla` | the same, unsigned | UMMLA | `--raya-simd-i8mm` (off) |
| `i32x4.usmmla` | the same, A unsigned and B signed | USMMLA | `--raya-simd-i8mm` (off) |

SDOT/UDOT exist on every Apple chip from A13 and M1, so they are on by default.
SMMLA and friends need the I8MM extension, which M1 and A14 lack; pass
`--raya-simd-i8mm` when you target M2/A15 or later. With a flag off, the
method body runs. Lanes wrap modulo 2^32, like the hardware.

<!-- run: raya --trace-raya-simd run -->
```raya
import 'raya:typed_data';

int _s8(int lane, int k) => (((lane >> (8 * k)) & 0xff) ^ 0x80) - 0x80;

extension Int8Dot on Int32x4 {
  /// Each int32 lane i plus the dot product of signed bytes 4i .. 4i + 3 of
  /// [a] and [b]. On arm64 this is one SDOT instruction.
  @pragma('raya:simd', 'i32x4.sdot')
  Int32x4 sdot(Int32x4 a, Int32x4 b) {
    int lane(int acc, int p, int q) =>
        acc +
        _s8(p, 0) * _s8(q, 0) +
        _s8(p, 1) * _s8(q, 1) +
        _s8(p, 2) * _s8(q, 2) +
        _s8(p, 3) * _s8(q, 3);
    return Int32x4(lane(x, a.x, b.x), lane(y, a.y, b.y), lane(z, a.z, b.z),
        lane(w, a.w, b.w));
  }
}

/// Dot product of two int8 vectors whose length is a multiple of 16.
int dotInt8(Int8List a, Int8List b) {
  final va = Int32x4List.view(a.buffer), vb = Int32x4List.view(b.buffer);
  var acc = Int32x4(0, 0, 0, 0);
  for (var i = 0; i < va.length; i++) {
    acc = acc.sdot(va[i], vb[i]); // 16 multiply-adds per instruction
  }
  return acc.x + acc.y + acc.z + acc.w;
}

void main() {
  const n = 4096;
  final a = Int8List(n), b = Int8List(n);
  for (var i = 0; i < n; i++) {
    a[i] = (i * 37) % 256 - 128;
    b[i] = (i * 91) % 256 - 128;
  }
  var reference = 0;
  for (var i = 0; i < n; i++) reference += a[i] * b[i];

  var got = 0;
  for (var rep = 0; rep < 500; rep++) got = dotInt8(a, b);
  print('sdot      = $got');
  print('reference = $reference');
}
```

Output with `raya --trace-raya-simd run int8_dot.ray` (repeated trace lines
removed):

```
RayaSimd: Function 'Int8Dot|sdot': static. -> i32x4.sdot
sdot      = -5068800
reference = -5068800
```

`raya --no-raya-simd run int8_dot.ray` prints the same two numbers using the
method body.

The results are exact as long as no int32 lane overflows. Each SDOT adds at
most 4 · 128 · 128 = 65,536 to a lane, so the accumulator can take 32,767
steps (524,272 bytes of each input) before a lane can overflow.

**Measured.** RAYA_PATCHES.md records, for an all-pairs Gram matrix of
4,096 vectors × 128 on one core of an Apple M5 Pro: `Float32x4` fma
65 GOPS, SDOT 156 GOPS, SMMLA 279 GOPS (exact). For large matrix products use
the matrix unit instead ([Matrix maths](matrix.md)); these intrinsics are for
the code around it and for CPUs without one.

## Byte table lookup: `i32x4.tbl`

`table.tbl(indices)` builds a new 16-byte vector: byte k of the result is byte
`indices[k]` of `table`, or 0 when that index is 16 or more. That is the arm64
TBL instruction with one table register, and it is how you express an
arbitrary byte shuffle (reverse, rotate, permute, translate) in one step. The
fannkuch-redux benchmark uses it: each prefix reversal and each rotation is one
TBL with a precomputed mask.

**Status:** in `main` (SP-024). The Raya SDK 0.0.1 used to check this page
predates it, so there the body runs; the result is the same, only slower. The
sample shows both what it computes and what that SDK's trace reports.

<!-- run: raya --trace-raya-simd run -->
```raya
import 'raya:typed_data';

int _byte(Int32x4 v, int k) {
  final lane = switch (k >> 2) { 0 => v.x, 1 => v.y, 2 => v.z, _ => v.w };
  return (lane >> (8 * (k & 3))) & 0xff;
}

extension ByteTable on Int32x4 {
  /// Byte k of the result is byte `indices[k]` of this vector, or 0 when that
  /// index is 16 or more. On arm64 this is one TBL instruction.
  @pragma('raya:simd', 'i32x4.tbl')
  Int32x4 tbl(Int32x4 indices) {
    int lane(int l) {
      var out = 0;
      for (var b = 3; b >= 0; b--) {
        final i = _byte(indices, 4 * l + b);
        out = (out << 8) | (i < 16 ? _byte(this, i) : 0);
      }
      return out;
    }

    return Int32x4(lane(0), lane(1), lane(2), lane(3));
  }
}

/// A vector holding the 16 given bytes.
Int32x4 bytes(List<int> b) {
  final v = Int32x4List(1);
  Uint8List.view(v.buffer).setAll(0, b);
  return v[0];
}

List<int> show(Int32x4 v) {
  final l = Int32x4List(1)..[0] = v;
  return Uint8List.view(l.buffer).toList();
}

/// Reverse the first k + 1 bytes of [p] with one table lookup per call.
Int32x4 flip(Int32x4 p, int k) =>
    p.tbl(bytes([for (var i = 0; i < 16; i++) i <= k ? k - i : i]));

void main() {
  final p = bytes([for (var i = 0; i < 16; i++) i]);
  Int32x4 r = p;
  for (var rep = 0; rep < 20000; rep++) {
    r = flip(p, 5); // repeated so the JIT optimizes flip()
  }
  print(show(r));
  // Indices of 16 or more give 0.
  print(show(p.tbl(bytes([15, 16, 17, 255, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]))));
}
```

Output on Raya SDK 0.0.1 with `raya --trace-raya-simd run tbl.ray` (repeated
trace lines removed):

```
RayaSimd: Function 'ByteTable|tbl': static.: no intrinsic for 'i32x4.tbl' with this signature
[5, 4, 3, 2, 1, 0, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15]
[15, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]
```

With a build of `main`, the trace line reads `-> i32x4.tbl` instead, and the
two result lines are the same. `--no-raya-simd` gives the same results.

This also shows the trace's main use: when a call you expected to become one
instruction didn't, the trace tells you why ("no intrinsic", "parameter N
doesn't match", "result doesn't match", or "is off for this target" when the
flag for that instruction is off).

## Float64 vectors: `Float64x4`, `Float64x8` and `fma`

`raya:typed_data` has float64 vectors of 4 and 8 lanes, `Float64x4` and
`Float64x8`, integer vectors of the same shapes, `Int64x2`, `Int64x4` and
`Int64x8` (masks, indices and bit patterns), and, through `Float64x2Ops`, the
same operations on the core `Float64x2`. `raya:math` has `fma(a, b, c)`.
In AOT code each operation is one instruction, or one per register-sized
piece:

| target | registers | a `Float64x8` op is |
|---|---|---|
| x64 AVX-512 (`--raya-simd-x64-isa=avx512`) | ZMM, 32 of them | 1 instruction |
| x64 AVX2 + FMA (`avx2`) | YMM | 2 instructions |
| x64 SSE2 / SSE4.2 (default, `sse4`) | XMM | 4 instructions (no `fma`, see below) |
| arm64 NEON | Q | 4 instructions |

An operation the target can't do in one instruction, such as `fma` on plain
SSE2, keeps its call, and its Raya body (an exact reference) runs instead.
Under `raya run`, on the web and on other architectures every operation is
its body, so the same program gives the same results everywhere.

**Same bits everywhere.** Every float operation rounds as IEEE 754 binary64
does, lane by lane: `+ - * /`, `sqrt` and `fma` are correctly rounded, and the
compiler never fuses or reorders anything the program didn't write: a
multiply followed by an add stays two roundings, and `fma` is the only fused
operation. `sum`, `minLane` and `maxLane` combine the lanes in one fixed
order (a halving tree: `(l0 + l4) + (l2 + l6)` ...). `min` and `max` are
`math.min` / `math.max` (a NaN wins, `-0.0 < 0.0`), on x64 too, where the
MINPD instruction differs. `truncateToInt` saturates and gives 0 for NaN.
The only difference a program can see between targets is the payload of a
NaN result.

| | operations |
|---|---|
| make | `Float64x8(l0, ...)`, `splat`, `zero`, `load(list, i)`, `gather(table, index, offset)`, `store(list, i)`, `[lane]` |
| arithmetic | `+ - * /`, unary `-`, `abs`, `sqrt`, `fma(b, c)` (`this * b + c`, one rounding), `min`, `max` |
| rounding | `floor`, `ceil`, `truncate`, `roundToEven` (SSE4.2, AVX2, AVX-512 and NEON) |
| compare | `equal`, `notEqual`, `lessThan`, `lessThanOrEqual`, `greaterThan`, `greaterThanOrEqual`: an `Int64xN` mask, -1 where it holds |
| select | `mask.select(t, f)`: `t`'s bits where the mask's are set, `f`'s elsewhere; `selectInt` for integer lanes |
| convert | `toBits`, `truncateToInt`, `Int64xN.toDouble`, `Int64xN.bitsToFloat` |
| across lanes | `sum`, `minLane`, `maxLane`; `Int64xN.sum` |
| integer | `+ - *`, `& \| ^ ~`, unary `-`, `<< >> >>>` by an `int`, `equal`, `greaterThan`, `lessThan` |

`load`, `store` and `gather` check their indices like `list[i]` does (a
`RangeError`, before anything is written). Values stay in registers: a
vector only becomes an object where it escapes (stored in a field, passed to
a function that isn't inlined), and a vector carried around a loop is a
register.

<!-- run: raya run -->
```raya
import 'raya:typed_data';

/// The dot product of a and b, 8 lanes at a time with fused multiply-adds.
double dot(Float64List a, Float64List b) {
  var acc = Float64x8.zero();
  var i = 0;
  for (; i + 8 <= a.length; i += 8) {
    acc = Float64x8.load(a, i).fma(Float64x8.load(b, i), acc);
  }
  var s = acc.sum();
  for (; i < a.length; i++) {
    s += a[i] * b[i];
  }
  return s;
}

/// out[i] = max(x[i] - k, 0), with a compare and a select.
void payoff(Float64List x, double k, Float64List out) {
  final strike = Float64x4.splat(k), zero = Float64x4.zero();
  for (var i = 0; i + 4 <= x.length; i += 4) {
    final d = Float64x4.load(x, i) - strike;
    d.greaterThan(zero).select(d, zero).store(out, i);
  }
}

void main() {
  final a = Float64List(1003), b = Float64List(1003);
  for (var i = 0; i < a.length; i++) {
    a[i] = i * 0.5;
    b[i] = 2.0;
  }
  print('dot = ${dot(a, b)}');
  final x = Float64List.fromList([90.0, 100.0, 110.0, 120.0]);
  final out = Float64List(4);
  payoff(x, 100.0, out);
  print(out);
}
```

Output:

```
dot = 502503.0
[0.0, 0.0, 10.0, 20.0]
```

**x64 targets.** An x64 snapshot is compiled for one instruction set, like
C's `-march`: `--raya-simd-x64-isa=sse2` (the default: any x86-64), `sse4`,
`avx2` (AVX2 + FMA), `avx512` (AVX-512 F/DQ/VL) or `native` (the compiling
machine's best). Pass it to the AOT compiler:

```sh
raya compile exe --extra-gen-snapshot-options=--raya-simd-x64-isa=avx512 -o app app.ray
```

A snapshot for `avx2` or `avx512` needs a CPU that has it. arm64 needs no
flag. Code written with these vectors runs about as fast as the same code in
C with intrinsics, and gives the same bits.

## The auto-vectoriser (AOT)

You don't always need `Float32x4` by hand. In AOT builds, Raya vectorises
element-wise loops over `Float32List` and `Float64List`: loops like
`y[i] = a * x[i] + y[i]`, including `if`/`else` inside the loop (turned into
compare + select), with a scalar tail for the last few elements. It processes 4
elements per iteration in `Float64x2` lanes, so the results are bit-identical
to the scalar loop: no reassociation, no fused multiply-add. Float64 loops are
vectorised on x64 too (in XMM, YMM or ZMM registers, with the same guarantee).

It only takes loops it can prove safe. The trace lists every loop it looks at
and why it skipped the others; reasons you'll see include "induction step is
not i + 1", "access to something other than Float32List/Float64List",
"loop-carried value other than i" (a running sum, for example, is a
reduction, not element-wise), "not an innermost loop" and "start may be
negative". It only works on lists the program allocated itself (internal typed
data), so two lists either are the same list or don't overlap.

<!-- run: raya run -->
```raya
import 'raya:typed_data';

/// y = a * x + y, element by element.
void saxpy(double a, Float64List x, Float64List y) {
  final n = y.length;
  for (var i = 0; i < n; i++) {
    y[i] = a * x[i] + y[i];
  }
}

void main() {
  final x = Float64List(1003), y = Float64List(1003);
  for (var i = 0; i < x.length; i++) {
    x[i] = i.toDouble();
    y[i] = (i % 3) - 1.0;
  }
  saxpy(0.5, x, y);
  var s = 0.0;
  for (final v in y) s += v;
  print('sum = $s');
}
```

Output:

```
sum = 251250.5
```

To see the vectoriser, compile with AOT and pass the trace flag to the AOT
compiler. `-v` makes `raya compile exe` show the compiler's output. The trace
covers every loop in the program, including the core libraries, so filter it:

```sh
raya compile exe -v -o saxpy --extra-gen-snapshot-options=--trace-raya-simd saxpy.ray | grep vectorising
./saxpy
```

```
RayaSimd: vectorising loop B16 (1 blocks, 2 arrays, 1 stores)
sum = 251250.5
```

Built with `--extra-gen-snapshot-options=--no-raya-simd-vectorize`, the
executable prints the same `sum = 251250.5`.

### Integer loops

Integer loops are vectorised too, in AOT builds on arm64 and x64: loops over
`Int8List` … `Uint64List` at `i` or `i + c`, with element-wise arithmetic at
the narrowest lane width that is proved exact, sums and other reductions, byte
dot products and multiply-accumulates. Whole loop nests that are matrix
products, polynomial products, FIR filters or 2-D convolutions go further: the
compiler hands each one to a kernel tuned for the CPU it runs on, and they run
faster than the same loops in C. → [Integer loops, faster than C](integer-vectorization.md)

## Flags

| flag | default | effect |
|---|---|---|
| `--raya-simd` | on | intrinsics and shuffle fusion on arm64; `--no-raya-simd` runs every method body instead |
| `--raya-simd-vectorize` | on | the AOT loop vectoriser |
| `--raya-simd-int-vectorize` | on | the AOT integer loop vectoriser (arm64 and x64) |
| `--raya-vec` | on | `Float64x4` / `Float64x8` / `Int64xN` and `fma` in vector registers (arm64, x64); `--no-raya-vec` runs their bodies |
| `--raya-simd-x64-isa=<isa>` | `sse2` | the x64 instruction set: `sse2`, `sse4`, `avx2`, `avx512`, `native` |
| `--raya-simd-dotprod` | on | SDOT/UDOT for `i32x4.sdot` / `udot` |
| `--raya-simd-i8mm` | off | SMMLA/UMMLA/USMMLA for `i32x4.smmla` / `ummla` / `usmmla` (M2/A15 and later) |
| `--trace-raya-simd` | off | print every replacement, every skipped call, and every loop the vectoriser considers |

JIT: `raya <flags> run file.ray`. AOT: `raya compile exe -v --extra-gen-snapshot-options=<flags> file.ray`
(several flags separated by commas).

## Further reading

- [Making Raya code fast](index.md)
- [Matrix maths on the CPU's matrix unit](matrix.md)
- [Allocation-free loops](allocation-free-loops.md)
