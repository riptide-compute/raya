# Exact maths

A floating-point number is an approximation. Most of the time the error is far
below anything you care about. At a boundary it decides the answer: "is this
angle at most 45°?", "are these two points the same distance away?", "is this
point on the line?" A value that should sit exactly on the boundary lands a
tiny bit to one side, and the program gives a different yes or no from the
mathematics.

When the inputs are whole numbers (pixel coordinates, grid cells, counts,
fixed-point money, quantised vectors) you can often avoid floating point
completely. Rewrite the test so it only adds and multiplies integers, and the
answer is exact. This page shows how, with one worked example, and explains
why the floating-point version goes wrong.

## Integers in Raya

A Raya `int` is a 64-bit two's-complement integer, on the VM and in AOT code. Adding,
subtracting and multiplying are exact as long as the result stays between
-2^63 and 2^63 - 1. Outside that range the result wraps around; there is no
error. So the one thing to check is the size of the largest intermediate value.
For numbers beyond 64 bits, `BigInt` is exact at any size, at a cost in speed.

Typed lists (`Int8List`, `Int16List`, `Int32List`, `Int64List`) store integers
at a fixed width, which keeps memory small and lets the hardware work on many
of them at once (see [SIMD](performance/simd.md) and
[matrix maths](performance/matrix.md)).

## Past 64 bits without `BigInt`: `mulHigh`

The product of two 64-bit integers can need 128 bits. `a * b` gives the low
64 bits (it wraps); `raya:math` gives the high 64 bits:

- `mulHigh(a, b)`: the high word of the signed 128-bit product;
- `mulHighUnsigned(a, b)`: the same with both read as unsigned 64-bit numbers.

Together, `mulHigh(a, b)` and `a * b` are the exact product. In AOT and
optimized code each call is one instruction (SMULH or UMULH on arm64, IMUL or
MUL on x64), so a sum of products can be kept exact in two or three machine
words, with no `BigInt` and no allocation:

```raya-fragment
import 'raya:math';

/// The exact sum of a[i] * b[i] as a signed 128-bit number (hi, lo).
(int, int) dot128(List<int> a, List<int> b) {
  var lo = 0, hi = 0;
  for (var i = 0; i < a.length; i++) {
    final pLo = a[i] * b[i], pHi = mulHigh(a[i], b[i]);
    final s = lo + pLo;
    // The carry out of the low word: s < lo as unsigned numbers.
    final carry = (s ^ 0x8000000000000000) < (lo ^ 0x8000000000000000) ? 1 : 0;
    hi += pHi + carry;
    lo = s;
  }
  return (hi, lo);
}
```

This is how exact polynomial arithmetic accumulates counts that outgrow
64 bits in one pass (two or three words per count), instead of repeating the
work modulo several primes. Elsewhere (the JIT before a function is
optimized, `--no-raya-int-intrinsics`, other CPUs) the functions compute the
same result in Raya; on the web, where an `int` is a JavaScript number, they
use `BigInt`. The guarding tests are `raya_mul_high_test.ray`,
`raya_mul_high_il_test.ray` and `mul_high_test.ray`.

## The 45° test, exact in quadrances and spreads

Two non-zero vectors `u` and `v` are at most 45° apart when the cosine of the
angle between them is at least cos 45° = 1/√2:

```
u·v / (|u| |v|)  >=  1/√2
```

The textbook way computes two square roots (for the lengths), a division and
an `acos`. Each step rounds.

The exact way removes every irrational number first:

1. If `u·v <= 0` the angle is 90° or more, so the answer is no.
2. Otherwise both sides are positive, so you may square them:
   `(u·v)² / (|u|² |v|²) >= 1/2`.
3. Multiply out the fractions: `2·(u·v)² >= |u|²·|v|²`.

`u·v`, `|u|²` (which is `u·u`, the quadrance of `u`) and `|v|²` are sums of
products of the coordinates, so with integer coordinates every value in step 3
is an integer. Step 2 is the rational-trigonometry statement that the cross
`(u·v)² / (Q(u) Q(v))` is at least 1/2, that is, the spread is at most 1/2.
Exact: integers only, no rounding.

Check the sizes before trusting it. With coordinates in [-20, 20], `|u|²` is at
most 3 · 20² = 1,200, `u·v` is at most 1,200, and `2·(u·v)²` is at most
2,880,000. Far below 2^63. In general, with every coordinate at most C in
absolute value, `2·(u·v)²` is at most 18·C⁴, which stays below 2^63 for C up
to 26,000; beyond that, split the computation or use `BigInt`.

## A runnable comparison

The program below makes 1,000 integer vectors with coordinates in [-20, 20]
(the same generator as the benchmark further down, so it is reproducible),
and counts the pairs that are at most 45° apart, once with the exact test and
once with `sqrt` + `acos`. For every pair the exact test accepts and the
floating-point test rejects, it records why.

<!-- run: raya run -->
```raya
import 'raya:math';
import 'raya:typed_data';

/// Counts pairs of integer 3D vectors that are at most 45 degrees apart,
/// once exactly with integers and once with sqrt + acos.
void main() {
  const n = 1000;
  final x = Int32List(n), y = Int32List(n), z = Int32List(n);

  // A fixed pseudo-random sequence: coordinates in [-20, 20], no zero vector.
  var s = 0x9E3779B97F4A7C15;
  int next() {
    s = s * 6364136223846793005 + 1442695040888963407; // wraps mod 2^64
    return (s >>> 33) % 41 - 20;
  }

  for (var i = 0; i < n;) {
    final a = next(), b = next(), c = next();
    if (a != 0 || b != 0 || c != 0) {
      x[i] = a;
      y[i] = b;
      z[i] = c;
      i++;
    }
  }

  // |u|² for every vector, once.
  final q = Int64List(n);
  for (var i = 0; i < n; i++) {
    q[i] = x[i] * x[i] + y[i] * y[i] + z[i] * z[i];
  }
  final len = Float64List(n);
  for (var i = 0; i < n; i++) {
    len[i] = sqrt(q[i].toDouble());
  }

  var exact = 0, float = 0, missedAt45 = 0, missedNaN = 0;
  for (var i = 0; i < n; i++) {
    for (var j = i + 1; j < n; j++) {
      final d = x[i] * x[j] + y[i] * y[j] + z[i] * z[j];

      // Exact: angle <= 45° means d > 0 and d² / (|u|²|v|²) >= cos²45° = 1/2,
      // that is 2·d² >= |u|²·|v|². Every value here is a small integer.
      final inExact = d > 0 && 2 * d * d >= q[i] * q[j];

      // Floating point: the textbook formula.
      final angle = acos(d / (len[i] * len[j]));
      final inFloat = angle <= pi / 4;

      if (inExact) exact++;
      if (inFloat) float++;
      if (inExact && !inFloat) {
        if (angle.isNaN) {
          missedNaN++;
        } else if (2 * d * d == q[i] * q[j]) {
          missedAt45++;
        }
      }
    }
  }

  print('pairs:                 ${n * (n - 1) ~/ 2}');
  print('exact count:           $exact');
  print('sqrt+acos count:       $float');
  print('missed, exactly 45°:   $missedAt45');
  print('missed, acos gave NaN: $missedNaN');
}
```

Output:

```
pairs:                 499500
exact count:           73505
sqrt+acos count:       73500
missed, exactly 45°:   4
missed, acos gave NaN: 1
```

The floating-point version finds 5 fewer pairs. It never counts a pair the
exact test rejects; every error is a pair it should have counted. Each one is
either a pair exactly on the 45° boundary or a pair pointing the same way
(0° apart) for which `acos` returned NaN.

With `const n = 4000;` the same program reports 1,179,183 exact and 1,179,023
with `sqrt` + `acos`: 160 missed, 137 of them exactly at 45° and 23 of them
NaN.

## Why floating point gets these pairs wrong

This program prints the intermediate values for two of the missed pairs:

<!-- run: raya run -->
```raya
import 'raya:math';

void show(List<int> u, List<int> v) {
  final d = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
  final qu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2];
  final qv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
  final c = d / (sqrt(qu.toDouble()) * sqrt(qv.toDouble()));
  print('u = $u, v = $v');
  print('  exact:  2·d² = ${2 * d * d}, |u|²·|v|² = ${qu * qv}');
  print('  float:  cos = $c, acos = ${acos(c)}, pi/4 = ${pi / 4}');
}

void main() {
  show([1, 5, -8], [-2, 0, -4]); // exactly 45° apart
  show([-12, 5, 17], [-12, 5, 17]); // the same direction, 0° apart
  print('1 / sqrt(2)      = ${1 / sqrt(2)}');
  print('sqrt(2) / 2      = ${sqrt(2) / 2}');
}
```

Output:

```
u = [1, 5, -8], v = [-2, 0, -4]
  exact:  2·d² = 1800, |u|²·|v|² = 1800
  float:  cos = 0.7071067811865475, acos = 0.7853981633974484, pi/4 = 0.7853981633974483
u = [-12, 5, 17], v = [-12, 5, 17]
  exact:  2·d² = 419528, |u|²·|v|² = 209764
  float:  cos = 1.0000000000000002, acos = NaN, pi/4 = 0.7853981633974483
1 / sqrt(2)      = 0.7071067811865475
sqrt(2) / 2      = 0.7071067811865476
```

**The 45° pair.** The exact test sees 1,800 = 1,800: the angle is exactly 45°.
The floating-point path has to represent 1/√2, which is irrational. A `double`
holds 53 significant bits, so `sqrt(90)`, `sqrt(20)`, their product and the
quotient are each rounded to the nearest representable value. The two
`double`s nearest to 1/√2 = 0.70710678118654752440… are

```
0.707106781186547461715…   (printed 0.7071067811865475)
0.707106781186547572737…   (printed 0.7071067811865476)
```

and the true value lies between them. The chain of roundings here ends on the
lower one, so the computed cosine is slightly too small and `acos` of it is
slightly too large: 0.7853981633974484. Meanwhile `pi / 4` is itself rounded
down from π/4 = 0.78539816339744830961… to 0.785398163397448278999…. Both
errors push the same way, so the comparison `angle <= pi / 4` fails. Notice
that even two ways of writing the same number, `1 / sqrt(2)` and
`sqrt(2) / 2`, round to different `double`s. Which side of the boundary you
land on depends on the order of operations, not on the geometry.

**The 0° pair.** `u·v` is 458 and `|u||v|` is `sqrt(458) * sqrt(458)`, which
rounds to slightly less than 458. The quotient comes out as
1.0000000000000002, just above 1. `acos` is only defined on [-1, 1], so it
returns NaN, and every comparison with NaN is false. The two vectors are
identical, yet the program says they are not within 45° of each other.

You can patch each symptom (clamp the cosine to [-1, 1], add an epsilon to the
comparison), but an epsilon trades the missed boundary pairs for wrongly
accepted pairs just outside the boundary, and choosing it needs an error
analysis of the whole expression. The integer test needs no tolerance because
nothing was rounded.

## Speed

The exact test is also less work: one integer multiply-compare instead of two
square roots, a division and an `acos` per pair. The benchmark notes for Raya
versus C measured the full 4,000-vector version (all 7,998,000 pairs) on an
Apple M5 Pro (18 cores, 48 GB, macOS 27.2.1), Raya SDK 0.0.1 main build of
2026-11-22 compiled with `raya compile exe`, C and C++ with Apple clang 21.0.0
`-O3 -mcpu=native`; 15 interleaved runs per variant with the 1-minute load
below 4.5, median and bootstrap 95% confidence interval:

| variant | median (95% CI) | result |
|---|---|---|
| Raya, exact integers (quadrances) | 36.0 ms (35.9–36.2) | 1,179,183 |
| C, sqrt + acos | 59.9 ms (59.6–60.1) | 1,179,023 (misses 160) |
| C++, std::sqrt + std::acos | 60.4 ms (60.3–60.6) | 1,179,023 (misses 160) |
| C, same exact integer test | 29.5 ms (29.4–29.7) | 1,179,183 |
| C++, same exact integer test | 24.2 ms (24.2–24.3) | 1,179,183 |
| Raya, sqrt + acos | 111 ms (110–112) | 1,179,023 (misses 160) |

Read this table carefully. Raya's exact version is 1.66× faster than C's
`sqrt` + `acos`, but C running the same integer test is 1.22× faster than Raya.
The gain comes from the formula, not from the language. Use the formula in any
language.

## The same idea elsewhere

Most geometric predicates on integer coordinates have an exact form. A few
common ones:

```raya-fragment
// Is p closer to a than to b? Compare quadrances (squared distances), exactly.
bool closerToA(int px, int py, int ax, int ay, int bx, int by) {
  final da = (px - ax) * (px - ax) + (py - ay) * (py - ay);
  final db = (px - bx) * (px - bx) + (py - by) * (py - by);
  return da < db;
}

// Which side of the line a -> b is p on? The sign of a 2D cross product:
// > 0 left, < 0 right, == 0 exactly on the line.
int side(int ax, int ay, int bx, int by, int px, int py) =>
    ((bx - ax) * (py - ay) - (by - ay) * (px - ax)).sign;

// Do u and v point in exactly the same direction? Cross product zero and
// dot product positive.
bool sameDirection(int ux, int uy, int uz, int vx, int vy, int vz) =>
    uy * vz - uz * vy == 0 &&
    uz * vx - ux * vz == 0 &&
    ux * vy - uy * vx == 0 &&
    ux * vx + uy * vy + uz * vz > 0;
```

For each one, work out the largest intermediate value from the range of your
inputs, as above, and make sure it stays below 2^63.

All-pairs tests like the 45° count are dot products of every vector with every
other one: the Gram matrix. When the coordinates fit in 8 or 16 bits, Raya's
runtime can compute that matrix exactly on the CPU's matrix unit; see
[Matrix maths](performance/matrix.md).
