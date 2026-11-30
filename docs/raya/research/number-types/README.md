# Number types from Wildberger's foundations, in Raya

Also on the web: [riptidecompute.com/raya/number-types](https://riptidecompute.com/raya/number-types).

*Research note, 30 November 2026. Samario Torres, Riptide. A prototype, not a shipped Raya library.*

N J Wildberger builds arithmetic from the ground up in his *Math Foundations* lectures: a natural number is an mset (an unordered list with repetition) of marks or of empty boxes, a polynomial is an mset of naturals, a matrix is an mset of pixels. This note asks a machine question about that theory: **what happens if Raya allocates bytes for msets and his other types directly, and builds exact arithmetic on them?**

**Short answer.** It works, and it pays off where an mset's counts are small numbers that fit in a byte, so the CPU's SIMD units can work on many of them at once.

- **Polynumbers (msets of naturals).** Exact polynomial products on Graviton3 run faster than C's scalar loop and than GMP for degrees from about 256 to 1,024, and about 5,000 times faster than a one-object-per-element version.
- **Maxels and bipolynumbers.** 760 to 2,300 times faster than the object versions, all exact.
- **Where it does not pay.** Natural numbers written out as msets of ones or zeros (tallies) are exponentially large. The box of zeros only becomes usable once it is compressed to a count, and that count *is* an ordinary `int` (or a `BigInt`).

111 property tests pass on Arm and x86. Every timed result was first checked against a second implementation.

## The types, from his lectures

We pulled 44 of his lectures with their transcripts and catalogued every definition, rule and law with a timestamp. His definitions changed over three eras: strings of ones and pairs (2009 to 2012), msets of marks with vexels and maxels (2015 to 2017), and nested empty boxes (2022 to 2023). Each citation below links to the moment in the video; MF227 is *Math Foundations 227*.

**Table 1.** Wildberger's number types, with the lecture and moment each definition comes from.

| Type | His definition | Operations he defines | Laws he states |
|---|---|---|---|
| Mset | an unordered list with repetition, [a a b] = [a b a] ([MF152 01:16](https://youtu.be/oW_285UcITw?t=76)) | sum = "dump both boxes into a third box" ([MF154 06:15](https://youtu.be/alMiaIbxNV4?t=375)); union = max, intersection = min of multiplicities ([09:14](https://youtu.be/alMiaIbxNV4?t=554), [09:30](https://youtu.be/alMiaIbxNV4?t=570)) | +, union, intersection commutative and associative; + distributes over union and intersection; absorption; cancellation ([MF156 17:37](https://youtu.be/L_EwOl9YPD0?t=1057)) |
| Natural number | 2009: a string of ones ([MF1 05:03](https://youtu.be/91c5Ti6Ddio?t=303)); 2016: an mset of marks ([MF187 01:18](https://youtu.be/vZ5ItJkfLy4?t=78)); 2022: an mset of zeros, 0 = [ ] ([MF227 07:07](https://youtu.be/4xoF2SRp194?t=427)) | sum = pool; product = for every pair, unit × unit = unit ([MF187 18:09](https://youtu.be/vZ5ItJkfLy4?t=1089)) | commutative, associative, distributive |
| Integer | 2009: a pair "m less n" ([MF12 02:24](https://youtu.be/YDBLXCFrihc?t=144)); 2016: marks and anti-marks that cancel ([MF205 11:22](https://youtu.be/mDTsu_PNyIE?t=682)); 2022 to 2023: anti-zero and red anti-boxes ([MF231](https://youtu.be/KQ1o_NYhQNA), [MF238](https://youtu.be/QsoIqf_wo3g)) | anti × anti = mark "is a definition that we make" ([MF206 09:08](https://youtu.be/SZmlo49D1NY?t=548)) | with anti-zero, distributivity **fails** at level zero: (0+0)×0ᵃ = 0ᵃ but 0×0ᵃ + 0×0ᵃ = 0 ([MF232 02:40](https://youtu.be/5Rr-ZT6A7cw?t=160)); it holds for black boxes ([MF238 27:04](https://youtu.be/QsoIqf_wo3g?t=1624)) |
| Rational | a pair a/b of integers, b ≠ 0, with a/b = c/d when ad = bc ([MF13 01:29](https://youtu.be/MDMG9Ljb8l0?t=89), [02:07](https://youtu.be/MDMG9Ljb8l0?t=127)) | (ad + bc)/bd and ac/bd ([04:41](https://youtu.be/MDMG9Ljb8l0?t=281)) | field laws ([06:05](https://youtu.be/MDMG9Ljb8l0?t=365)) |
| Polynumber | 2010: a vertical list of numbers ([MF57 06:07](https://youtu.be/-Ad6pYjCAmg?t=367)); 2022: "an mset of natural numbers", the list is its multiplicity list ([MF227 10:13](https://youtu.be/4xoF2SRp194?t=613), [35:46](https://youtu.be/4xoF2SRp194?t=2146)) | product [a + b : a ∈ A, b ∈ B], e.g. [2 3] × [1 1 0] = [3 3 2 4 4 3] ([MF227 26:44](https://youtu.be/4xoF2SRp194?t=1604)) | + and × commutative, associative, distributive ([MF227 31:01](https://youtu.be/4xoF2SRp194?t=1861)) |
| Caret | A ^ B = [a × b : a ∈ A, b ∈ B]: "to define multiplication, we added them. To define exponentiation, we're going to multiply them" ([MF229 21:23](https://youtu.be/TqKacqHS-fA?t=1283)); named caret in [MF230 27:44](https://youtu.be/62mY0kRQgsg?t=1664) | | commutative, associative; (A+B)^C = A^C + B^C; 1 ^ A counts A, "exponentiating with one is just basically counting"; α₀ = [1] is the identity ([MF229 30:19](https://youtu.be/TqKacqHS-fA?t=1819)) |
| Multinumber | "an mset of polynumbers" ([MF227 11:58](https://youtu.be/4xoF2SRp194?t=718)); variables αₙ = [[n]], "just ordinary algebra, but with lots of different variables" ([MF228 29:37](https://youtu.be/CScJqApRPZg?t=1777)) | the same +, × and ^ | (1 + α₀ + α₁) ^ (1 + α₀²) = 4 + α₀² + α₁² ([MF230 22:22](https://youtu.be/62mY0kRQgsg?t=1342)) |
| Vexel | an mset of singletons [n] ([MF171 09:32](https://youtu.be/BzMT1m8b-QM?t=572)); [n]·[m] = [n + m], so vexels multiply like polynumbers ([MF190 12:39](https://youtu.be/OFzl37nX58A?t=759)) | base-2 vexels add the exchange rule "[n] together with [n] equals [n+1]" ([MF191 13:21](https://youtu.be/gl-9c-Fy6Ao?t=801)) | equality = reachable by exchanges |
| Maxel | an mset of pixels [m, n] ([MF166 00:38](https://youtu.be/rL2GKPmTO5Y?t=38)); [k, l]·[m, n] = [k, n] if l = m, else "nothing" ([18:03](https://youtu.be/rL2GKPmTO5Y?t=1083)); any two maxels multiply ([31:41](https://youtu.be/rL2GKPmTO5Y?t=1901)) | | associative ([23:54](https://youtu.be/rL2GKPmTO5Y?t=1434)); (ab)ᵀ = bᵀaᵀ ([20:02](https://youtu.be/rL2GKPmTO5Y?t=1202)); partial identities e_J ([MF169 24:46](https://youtu.be/F3jknkKAIv4?t=1486)) |
| Bipolynumber | a finite 2-D array of numbers ([MF65 32:08](https://youtu.be/_9FvrO1JTTI?t=1928)) | c(i, j) = Σ a(k, l)·b(m, n) over k + m = i, l + n = j ([37:20](https://youtu.be/_9FvrO1JTTI?t=2240)) | |

Not found in his lectures (up to MF238): a box-arithmetic version of the rationals, and "hypernatural" numbers. The 2009 star-k operations ([MF17](https://youtu.be/wPEYoW0Mj1U)) are hyperoperations, not types.

## The Raya types and how each one sits in memory

Every operation is exact or raises `ExactOverflow`; nothing wraps. Counts widen from `int` (64-bit) to `BigInt` automatically, the way `int` and `BigInt` relate. Anti-elements are negative counts (Wildberger's 2016 anti-mark model, which keeps every law); his 2023 coloured anti-box model, where distributivity fails, is left to the one-object-per-element reference.

**Table 2.** The prototype's types: each one is a layout of counts, measured against a one-object-per-element version of the same type.

| Raya type | What it stores | Wildberger's type | Relation to int and BigInt |
|---|---|---|---|
| `ByteMset` | one byte per element: the natural n is n zero bytes (a tally) | natural number as an mset of zeros | the uncompressed box; a b-bit number needs 2ᵇ bytes |
| `CountMset` | one int32 count per letter, in a packed layout for the CPU's SIMD units | mset over an alphabet | union and intersection are max and min of counts |
| `PolyMset` | one count per natural: int64 counts, `BigInt` counts when a count outgrows int64; byte counts for small counts | polynumber (an mset of naturals) | a box of zeros compressed to its count **is** `int` |
| `PackedPoly` | a small polynumber in one 64-bit word, one byte per natural 0 … 7 (a value class) | a monomial of a multinumber | the standard packed-monomial layout of computer algebra |
| `Multinumber` | sorted (word, int64 count) pairs, 16 bytes per distinct monomial | multinumber | polynomials in many variables with integer coefficients |
| `DenseMaxel` | rows × columns of counts | maxel | the product is an integer matrix product over the shared middle index |
| `BipolyMset` | the same array as a maxel | bipolynumber | the product is a 2-D convolution |
| `VexelNat` | one count per position, base 2ᵏ (k = 8 or 16), carries deferred | vexel | the normalised vexel is BigInt's binary digits |
| `BoxPool` | hash-consed boxes: every distinct box stored once, as (child id, multiplicity) pairs | nested boxes (2022 box arithmetic) | the natural 10⁹ is one pair; equality is id equality |
| `Rat64` | two int64 in lowest terms, denominator > 0 (a value class, kept in registers) | rational number | falls back to a BigInt rational |

![The natural 6 as a tally, as a count and as a base-2 vexel](images/layout-tally.png)

*Figure 1. The natural 6 as a tally (6 bytes), as one count (an `int`), and as a base-2 vexel (binary 110).*

![CountMset: one int32 count per letter](images/layout-countmset.png)

*Figure 2. `CountMset`: one int32 count per letter, packed for the CPU's SIMD units.*

![PolyMset: a polynumber as counts](images/layout-polymset.png)

*Figure 3. `PolyMset`: a polynumber as its multiplicity list, int64 counts or a packed byte layout for small counts.*

![PackedPoly: a small polynumber in one 64-bit word](images/layout-packedpoly.png)

*Figure 4. `PackedPoly`: a small polynumber in one 64-bit word, the monomial of a multinumber.*

![Maxels and bipolynumbers share one count array](images/layout-maxel.png)

*Figure 5. Maxels and bipolynumbers share the array and differ only in the product.*

![BoxPool: every distinct box stored once](images/layout-boxpool.png)

*Figure 6. `BoxPool`: every distinct box is stored once; the natural 10⁹ is one pair.*

![Rat64: an exact rational in two registers](images/layout-rat64.png)

*Figure 7. `Rat64`: an exact rational in two registers.*

## Laws and how they are tested

`raya test` runs 111 tests, and all pass on linux-arm64 (Graviton3) and linux-x64 (Xeon Platinum 8175M) with Raya 0.4.0.

- **Every law in the first table is a seeded property test**: 40 to 300 random cases each, for sum, union, intersection, product and caret on every type (commutativity, associativity, distributivity, identities, absorption, cancellation, (A+B)^C = A^C + B^C, 1 ^ A = the count of A, transpose of a product).
- **Every type is cross-checked** against a straightforward one-object-per-element implementation (boxes, msets as sorted lists, polynumbers and bipolynumbers over the rationals, maxels as maps of pixels) or against `BigInt` and the BigInt rational.
- **His worked examples are tests**: [2 3] × [1 1 0] = [3 3 2 4 4 3]; [0 3] × [1 4] × [2 7]; (4, 1)·(3, 7); [0 0 1 1 1 2 3 3 3 3] = 2 + 3α + α² + 4α³; the maxel product of MF166; the caret [[1 2] 4] ^ [0 [0 3]] of MF229; the multinumber caret of MF230; Euler's product ∏^[1, p, p², …] = [1, 2, …, n]; [1 … n] ^ [1 … n] = the divisor counts; and the Möbius function from the divisibility maxel.
- **Every product implementation of a type is tested equal** to the others on random inputs.
- **Every benchmark row is checked against a second implementation before it is timed.**

Testing found three bugs in the prototype's own tests, all fixed before the measurements: a comparison that relied on an unnormalised `compareTo`, a 40-bit `Rat64` test that expected results which legitimately overflow, and a multinumber benchmark that asked for 15 distinct polynumbers from a space of 8.

## Results

Setup: AWS Fargate, us-west-2, one 2-vCPU task per type and size (53 per architecture, plus reruns; 134 tasks, 3.4 task-hours in all). arm64 is Graviton3 (Neoverse-V1); one point (boxes of naturals, n = 1,000) landed on Graviton2. x64 is Xeon Platinum 8259CL and 8175M. Raya 0.4.0 AOT (`raya compile exe`), single thread, best of 5 blocks of at least 60 ms. Baselines: C with gcc -O3 -march=native, and GMP 6.3 (Ubuntu 24.04). Times are per operation on arm64 unless stated.

### Where the mset layouts win

**Table 3.** Wins, arm64 single thread. "Object version" is the one-object-per-element implementation of the same type.

| What | Ours | Others |
|---|---|---|
| Polynumber product, counts 0 … 255, degree 256 | 12.3 µs | C int64 16.0 µs, GMP 18.9 µs, object version 63.8 ms (5,200×) |
| Polynumber product, degree 1,024 | 87 µs | GMP 97 µs, C 252 µs |
| Caret A ^ B, degree 256 | 0.66 ms | Raya BigInt 5.6 ms |
| Maxel product, 0/1 counts, 512 × 512 | 10.3 ms | C int64 22 ms (C byte loop 4.6 ms is faster); object version at 64 × 64: 32.7 ms against our 43 µs (760×) |
| Möbius maxel, n = 64 | 82 µs | object version 748 µs |
| Bipolynumber product, 32 × 32 | 0.47 ms | object version 1.10 s (2,300×) |
| Multinumber product, 15 terms | 20.6 µs | object version 253 µs (12×); caret 6.0 µs against 54 µs (9×) |
| Multinumber product, 2,048 × 2,048 terms | 0.61 s (4.2 M term pairs, 676 k result terms) | object version not feasible |
| Boxes of naturals up to n = 1,000: product | 42 µs, flat in n | object version 4.2 ms, growing with n (100×) |
| Rationals with 8-bit parts: a + b | 100 ns | Raya BigInt rational 835 ns (8×); GMP mpq 78 ns |
| Mset sum, alphabet 65,536 | 116 µs | Raya scalar loop 205 µs, `Map<int, int>` 3.1 ms |

### Where they lose

- **Tallies (unary naturals).** The tally costs n bytes: 10⁷ + 10⁷ takes 6.1 ms against about 1 ns for `int`; 1,000 × 1,000 writes a million bytes in 341 µs. A b-bit number needs 2ᵇ bytes. The box of zeros is only usable compressed, and the compression is `int` (`BigInt` beyond 64 bits).
- **Vexels as a bignum.** Deferring carries does not pay: the product is 8 to 48 times slower than Raya's `BigInt` (4,096 bits: 43 µs against 5.4 µs; GMP 2.1 µs), and summing many 1,024-bit numbers costs 65 ns per term against 37 ns. `BigInt` already is the normalised vexel.
- **GMP at large sizes.** Past degree about 2,000, GMP's subquadratic multiplication beats our quadratic products (degree 4,096: GMP 0.54 ms, ours 0.96 ms). Polynumbers with 40-bit counts are 15 to 30 times behind GMP; Raya's `BigInt` is the bottleneck there.
- **Small polynumbers.** Below degree about 128, C's scalar int64 loop is faster (degree 64: C 1.1 µs, ours 2.9 µs).
- **x86.** Raya has no SIMD intrinsics on x86-64 yet, so the byte layouts run scalar code there (polynumber degree 4,096: 55 ms against 27 ms for int64 counts) and C is 3 to 6 times faster. The Xeons do have the matching SIMD instructions, so this is a compiler gap, not a hardware one.
- **Small random boxes.** The hash-consed pool is 2 to 8 times slower than the object version on depth-3 boxes of tiny naturals; it wins only when elements repeat or naturals are large.
- **Rationals against GMP.** `Rat64` is 1.3 to 3.5 times behind GMP's mpq (8-bit parts: 100 ns against 78 ns; 30-bit parts: 365 ns against 103 ns).
- **Mset counts against C.** C's auto-vectorised int32 add is 4 to 11 times faster than our count layout; at alphabet 16 our vector path is slower than a plain loop.

### Charts

Each chart shows arm64 on the left and x64 on the right, log scales, nanoseconds per operation.

![Polynumber product against C, GMP, Raya BigInt and the object versions](images/chart-poly-mul.png)

*Figure 8. Polynumber product: our byte counts against C, GMP, Raya `BigInt` and the object versions.*

![Maxel product](images/chart-maxel-mul.png)

*Figure 9. Maxel product, 0/1 counts.*

![Caret](images/chart-caret.png)

*Figure 10. Caret A ^ B.*

![Bipolynumber product](images/chart-bipoly-mul.png)

*Figure 11. Bipolynumber product.*

![Multinumber product](images/chart-multi-mul.png)

*Figure 12. Multinumber product.*

![Boxes of naturals: hash-consed pool against the object version](images/chart-hboxnat-mul.png)

*Figure 13. Boxes of naturals: the hash-consed pool against the object version.*

![Small random boxes: the pool loses](images/chart-hbox-caret.png)

*Figure 14. Small random boxes: the pool loses.*

![Natural numbers: tally against int, BigInt and GMP](images/chart-nat-add.png)

*Figure 15. Natural numbers, n + n: the tally against `int`, `BigInt` and GMP.*

![Natural numbers: product](images/chart-nat-mul.png)

*Figure 16. Natural numbers, n × n.*

![Vexels against BigInt and GMP: vexels lose](images/chart-vexel-mul.png)

*Figure 17. Naturals as vexels against `BigInt` and GMP: vexels lose.*

![Summing many naturals](images/chart-vexel-sum.png)

*Figure 18. Summing many 1,024-bit naturals.*

![Rationals: a + b](images/chart-rat-add.png)

*Figure 19. Rationals: a + b.*

![Rationals: a × b](images/chart-rat-mul.png)

*Figure 20. Rationals: a × b.*

![Mset sum](images/chart-mset-add.png)

*Figure 21. Mset sum (pooling) over an alphabet.*

![Polynumbers with 40-bit counts](images/chart-polybig-mul.png)

*Figure 22. Polynumbers with 40-bit counts: GMP wins.*

![Möbius maxel of divisibility](images/chart-maxel-mobius.png)

*Figure 23. The Möbius maxel of divisibility on 1 … n.*

### Memory

**Table 4.** Payload bytes per value. For the object versions, measured RSS growth per value.

| Value | Ours | Object version |
|---|---|---|
| natural 100 | 8 B as an `int`; one 16 B pool pair; 100 B as a tally | 1,370 B |
| polynumber, degree 64 | 520 B (int64 counts), 65 B (byte counts) | 7,100 B (polynumber over the rationals) |
| maxel 32 × 32, half full | 8,192 B (int64), 1,024 B (bytes) | 20,700 B (map of pixels) |
| rational | 16 B in registers (31 B when boxed in a list) | two `BigInt`s |
| polynumber inside a multinumber | 8 B word + 8 B count | a box of boxes |

### Every measurement

<details><summary>Show all 286 rows (ns per operation; blank = not run on that architecture)</summary>

| case | operation | size | implementation | arm64 ns | x64 ns | bytes |
|---|---|---|---|---|---|---|
| bipoly | mul | 8 | ours: byte counts, SIMD | 1.845e+04 | 3.109e+04 | 512 |
| bipoly | mul | 8 | reference: Bipolynumber over Q | 4.49e+06 | 5.525e+06 |  |
| bipoly | mul | 32 | ours: byte counts, SIMD | 4.703e+05 | 3.619e+06 | 8192 |
| bipoly | mul | 32 | reference: Bipolynumber over Q | 1.095e+09 | 1.378e+09 |  |
| bipoly | mul | 128 | ours: byte counts, SIMD | 5.644e+07 | 8.683e+08 | 131072 |
| caret | caret | 16 | Raya BigInt | 1.417e+04 | 1.801e+04 |  |
| caret | caret | 16 | ours: int64 kernel | 1359 | 2144 | 136 |
| caret | caret | 16 | reference: sorted element list (Mset) | 7.744e+08 | 9.639e+08 |  |
| caret | caret | 64 | Raya BigInt | 2.131e+05 | 2.491e+05 |  |
| caret | caret | 64 | ours: int64 kernel | 2.075e+04 | 3.116e+04 | 520 |
| caret | caret | 256 | Raya BigInt | 5.6e+06 | 7.597e+06 |  |
| caret | caret | 256 | ours: int64 kernel | 6.606e+05 | 9.912e+05 | 2056 |
| caret | caret | 1024 | Raya BigInt | 2.056e+08 | 2.636e+08 |  |
| caret | caret | 1024 | ours: int64 kernel | 1.106e+07 | 1.508e+07 | 8200 |
| caret | caret | 4096 | ours: int64 kernel | 2.252e+08 | 4.809e+08 | 32776 |
| hbox | caret | 2 | ours: hash-consed boxes | 6836 | 7856 |  |
| hbox | caret | 2 | reference: one object per element (Box) | 1468 | 1720 |  |
| hbox | caret | 3 | ours: hash-consed boxes | 9768 | 1.114e+04 |  |
| hbox | caret | 3 | reference: one object per element (Box) | 4178 | 5008 |  |
| hbox | caret | 4 | ours: hash-consed boxes | 1.968e+04 | 2.124e+04 |  |
| hbox | caret | 4 | reference: one object per element (Box) | 1.686e+04 | 1.876e+04 |  |
| hbox | mul | 2 | ours: hash-consed boxes | 6184 | 7045 |  |
| hbox | mul | 2 | reference: one object per element (Box) | 784.8 | 896.9 |  |
| hbox | mul | 3 | ours: hash-consed boxes | 8286 | 9296 |  |
| hbox | mul | 3 | reference: one object per element (Box) | 1894 | 2264 |  |
| hbox | mul | 4 | ours: hash-consed boxes | 1.496e+04 | 1.628e+04 |  |
| hbox | mul | 4 | reference: one object per element (Box) | 2827 | 3138 |  |
| hboxnat | caret | 10 | ours: hash-consed boxes | 1.797e+04 | 2.091e+04 |  |
| hboxnat | caret | 10 | reference: one object per element (Box) | 2.707e+05 | 3.133e+05 |  |
| hboxnat | caret | 1000 | ours: hash-consed boxes | 5.62e+04 (Graviton2) | 4.861e+04 |  |
| hboxnat | caret | 100000 | ours: hash-consed boxes | 4.054e+04 | 4.732e+04 |  |
| hboxnat | mul | 10 | ours: hash-consed boxes | 1.334e+04 | 1.554e+04 |  |
| hboxnat | mul | 10 | reference: one object per element (Box) | 5.552e+04 | 7.057e+04 |  |
| hboxnat | mul | 1000 | ours: hash-consed boxes | 4.226e+04 (Graviton2) | 3.641e+04 |  |
| hboxnat | mul | 1000 | reference: one object per element (Box) | 4.174e+06 (Graviton2) | 3.568e+06 |  |
| hboxnat | mul | 100000 | ours: hash-consed boxes | 3.042e+04 | 3.55e+04 |  |
| maxel | mobius | 16 | ours: int64 kernel | 2008 | 3928 |  |
| maxel | mobius | 16 | reference: Maxel as a map of pixels | 3.86e+04 | 4.935e+04 |  |
| maxel | mobius | 64 | ours: int64 kernel | 8.19e+04 | 1.761e+05 |  |
| maxel | mobius | 64 | reference: Maxel as a map of pixels | 7.483e+05 | 9.256e+05 |  |
| maxel | mobius | 256 | ours: int64 kernel | 5.464e+06 | 1.002e+07 |  |
| maxel | mul | 16 | C int64, gcc -O3 -march=native | 666.8 | 966.8 | 2048 |
| maxel | mul | 16 | C u8 dot, gcc -O3 -march=native | 501.9 | 1168 | 256 |
| maxel | mul | 16 | ours: int64 kernel | 3748 | 5089 | 2048 |
| maxel | mul | 16 | ours: int64 kernel, counts ±1000 | 6139 | 7055 | 2048 |
| maxel | mul | 16 | reference: Maxel as a map of pixels | 2.717e+05 | 3.019e+05 |  |
| maxel | mul | 16 | ours: byte counts, SIMD | 2396 | 1.783e+04 | 2048 |
| maxel | mul | 64 | C int64, gcc -O3 -march=native | 3.22e+04 | 6.663e+04 | 32768 |
| maxel | mul | 64 | C u8 dot, gcc -O3 -march=native | 1.127e+04 | 3.62e+04 | 4096 |
| maxel | mul | 64 | ours: int64 kernel | 1.87e+05 | 2.061e+05 | 32768 |
| maxel | mul | 64 | ours: int64 kernel, counts ±1000 | 3.61e+05 | 3.496e+05 | 32768 |
| maxel | mul | 64 | reference: Maxel as a map of pixels | 3.275e+07 | 3.666e+07 |  |
| maxel | mul | 64 | ours: byte counts, SIMD | 4.318e+04 | 9.751e+05 | 32768 |
| maxel | mul | 256 | C int64, gcc -O3 -march=native | 2.688e+06 | 3.289e+06 | 524288 |
| maxel | mul | 256 | C u8 dot, gcc -O3 -march=native | 5.355e+05 | 2.101e+06 | 65536 |
| maxel | mul | 256 | ours: int64 kernel | 1.138e+07 | 1.12e+07 | 524288 |
| maxel | mul | 256 | ours: int64 kernel, counts ±1000 | 2.244e+07 | 2.1e+07 | 524288 |
| maxel | mul | 256 | ours: byte counts, SIMD | 1.39e+06 | 5.948e+07 | 524288 |
| maxel | mul | 512 | C int64, gcc -O3 -march=native | 2.241e+07 | 2.816e+07 | 2097152 |
| maxel | mul | 512 | C u8 dot, gcc -O3 -march=native | 4.603e+06 | 1.657e+07 | 262144 |
| maxel | mul | 512 | ours: int64 kernel | 8.402e+07 | 8.451e+07 | 2097152 |
| maxel | mul | 512 | ours: int64 kernel, counts ±1000 | 1.581e+08 | 1.613e+08 | 2097152 |
| maxel | mul | 512 | ours: byte counts, SIMD | 1.032e+07 | 4.717e+08 | 2097152 |
| mset | add | 16 | C int32 add, auto-vectorised | 4.156 | 11.57 | 64 |
| mset | add | 16 | ours: int32 counts, SIMD | 59.82 | 89.59 | 64 |
| mset | add | 16 | Raya Int32List loop | 27.64 | 45.7 | 64 |
| mset | add | 16 | Raya Map<int, int> | 513.8 | 640.5 |  |
| mset | add | 16 | reference: sorted element list (Mset) | 4510 | 5183 | 144 |
| mset | add | 256 | C int32 add, auto-vectorised | 28.61 | 27.64 | 1024 |
| mset | add | 256 | ours: int32 counts, SIMD | 191.6 | 245.5 | 1024 |
| mset | add | 256 | Raya Int32List loop | 393.3 | 508.3 | 1024 |
| mset | add | 256 | Raya Map<int, int> | 8370 | 1.005e+04 |  |
| mset | add | 256 | reference: sorted element list (Mset) | 1.615e+05 | 1.784e+05 | 3168 |
| mset | add | 4096 | C int32 add, auto-vectorised | 457.2 | 745.3 | 16384 |
| mset | add | 4096 | ours: int32 counts, SIMD | 1787 | 2593 | 16384 |
| mset | add | 4096 | Raya Int32List loop | 5670 | 7480 | 16384 |
| mset | add | 4096 | Raya Map<int, int> | 1.288e+05 | 1.587e+05 |  |
| mset | add | 4096 | reference: sorted element list (Mset) | 3.081e+06 | 3.43e+06 | 49016 |
| mset | add | 65536 | C int32 add, auto-vectorised | 1.026e+04 | 1.173e+04 | 262144 |
| mset | add | 65536 | ours: int32 counts, SIMD | 1.163e+05 | 2.481e+05 | 262144 |
| mset | add | 65536 | Raya Int32List loop | 2.048e+05 | 3.557e+05 | 262144 |
| mset | add | 65536 | Raya Map<int, int> | 3.071e+06 | 5.286e+06 |  |
| mset | union | 16 | ours: int32 counts, SIMD | 59.54 | 118.7 | 64 |
| mset | union | 256 | ours: int32 counts, SIMD | 192.8 | 934.6 | 1024 |
| mset | union | 4096 | ours: int32 counts, SIMD | 1842 | 1.375e+04 | 16384 |
| mset | union | 65536 | ours: int32 counts, SIMD | 1.274e+05 | 6.392e+05 | 262144 |
| multi | caret | 8 | ours: packed 64-bit words | 6483 | 8631 | 112 |
| multi | caret | 8 | reference: one object per element (Box) | 4.689e+04 | 5.393e+04 |  |
| multi | caret | 15 | ours: packed 64-bit words | 5977 | 7921 | 112 |
| multi | caret | 15 | reference: one object per element (Box) | 5.435e+04 | 6.185e+04 |  |
| multi | mul | 8 | ours: packed 64-bit words | 7763 | 9344 | 128 |
| multi | mul | 8 | reference: one object per element (Box) | 4.678e+04 | 5.606e+04 |  |
| multi | mul | 15 | ours: packed 64-bit words | 2.078e+04 | 2.445e+04 | 240 |
| multi | mul | 15 | reference: one object per element (Box) | 2.527e+05 | 3.067e+05 |  |
| multi | mul | 256 | ours: packed words, many terms | 3.129e+07 | 3.962e+07 | 4096 |
| multi | mul | 2048 | ours: packed words, many terms | 6.098e+08 | 8.803e+08 | 32768 |
| nat | add | 10 | Raya BigInt | 23.05 | 32.88 | 24 |
| nat | add | 10 | C int64, gcc -O3 -march=native | 0.3614 | 0.176 | 8 |
| nat | add | 10 | ours: int64 counts | 31.5 | 45.96 | 8 |
| nat | add | 10 | GMP mpz | 5.391 | 7.829 | 16 |
| nat | add | 10 | Raya int (native int64) | 1.023 | 1.296 | 8 |
| nat | add | 10 | reference: one object per element (Box) | 1024 | 1344 |  |
| nat | add | 10 | tally: mset of zeros, 1 byte each | 16.69 | 41.08 | 10 |
| nat | add | 1000 | Raya BigInt | 23.45 | 32.84 | 24 |
| nat | add | 1000 | C int64, gcc -O3 -march=native | 0.3607 | 0.1751 | 8 |
| nat | add | 1000 | ours: int64 counts | 32.07 | 45.92 | 8 |
| nat | add | 1000 | GMP mpz | 5.391 | 7.82 | 16 |
| nat | add | 1000 | Raya int (native int64) | 1.027 | 1.295 | 8 |
| nat | add | 1000 | reference: one object per element (Box) | 7.485e+04 | 9.76e+04 |  |
| nat | add | 1000 | tally: mset of zeros, 1 byte each | 201.4 | 197.6 | 1000 |
| nat | add | 100000 | Raya BigInt | 23.65 | 32.87 | 24 |
| nat | add | 100000 | C int64, gcc -O3 -march=native | 0.3623 | 0.176 | 8 |
| nat | add | 100000 | ours: int64 counts | 32.39 | 45.89 | 8 |
| nat | add | 100000 | GMP mpz | 5.42 | 7.838 | 16 |
| nat | add | 100000 | Raya int (native int64) | 1.027 | 1.295 | 8 |
| nat | add | 100000 | reference: one object per element (Box) | 1.278e+07 | 1.986e+07 |  |
| nat | add | 100000 | tally: mset of zeros, 1 byte each | 1.881e+04 | 2.295e+04 | 100000 |
| nat | add | 10000000 | Raya BigInt | 23.64 | 32.73 | 24 |
| nat | add | 10000000 | C int64, gcc -O3 -march=native | 0.3612 | 0.1754 | 8 |
| nat | add | 10000000 | ours: int64 counts | 31.98 | 45.83 | 8 |
| nat | add | 10000000 | GMP mpz | 5.396 | 7.802 | 16 |
| nat | add | 10000000 | Raya int (native int64) | 1.014 | 1.295 | 8 |
| nat | add | 10000000 | tally: mset of zeros, 1 byte each | 6.135e+06 | 1.242e+07 | 10000000 |
| nat | mul | 10 | Raya BigInt | 23.1 | 33.31 | 24 |
| nat | mul | 10 | C int64, gcc -O3 -march=native | 0.3017 | 0.2796 | 8 |
| nat | mul | 10 | ours: int64 counts | 57.6 | 77.23 | 8 |
| nat | mul | 10 | GMP mpz | 6.313 | 8.752 | 16 |
| nat | mul | 10 | Raya int (native int64) | 1.172 | 1.619 | 8 |
| nat | mul | 10 | reference: one object per element (Box) | 1.609e+04 | 1.848e+04 |  |
| nat | mul | 10 | tally: mset of zeros, 1 byte each | 120.9 | 247.4 | 10 |
| nat | mul | 1000 | Raya BigInt | 23.58 | 33.45 | 24 |
| nat | mul | 1000 | C int64, gcc -O3 -march=native | 0.3044 | 0.279 | 8 |
| nat | mul | 1000 | ours: int64 counts | 57.52 | 76.17 | 8 |
| nat | mul | 1000 | GMP mpz | 6.309 | 8.731 | 16 |
| nat | mul | 1000 | Raya int (native int64) | 1.146 | 1.619 | 8 |
| nat | mul | 1000 | tally: mset of zeros, 1 byte each | 3.406e+05 | 6.818e+05 | 1000 |
| nat | mul | 100000 | Raya BigInt | 22.9 | 31.32 | 24 |
| nat | mul | 100000 | C int64, gcc -O3 -march=native | 0.3043 | 0.2791 | 8 |
| nat | mul | 100000 | ours: int64 counts | 57.92 | 76.28 | 8 |
| nat | mul | 100000 | GMP mpz | 6.335 | 8.746 | 16 |
| nat | mul | 100000 | Raya int (native int64) | 1.169 | 1.619 | 8 |
| nat | mul | 10000000 | Raya BigInt | 23.26 | 31.33 | 24 |
| nat | mul | 10000000 | C int64, gcc -O3 -march=native | 0.3044 | 0.2788 | 8 |
| nat | mul | 10000000 | ours: int64 counts | 57.26 | 76.37 | 8 |
| nat | mul | 10000000 | GMP mpz | 6.312 | 8.75 | 16 |
| nat | mul | 10000000 | Raya int (native int64) | 1.159 | 1.62 | 8 |
| poly | add | 16 | ours: int64 counts | 227.8 | 311.6 | 136 |
| poly | add | 64 | ours: int64 counts | 807.5 | 1001 | 520 |
| poly | add | 256 | ours: int64 counts | 3058 | 4020 | 2056 |
| poly | add | 1024 | ours: int64 counts | 1.226e+04 | 1.522e+04 | 8200 |
| poly | add | 4096 | ours: int64 counts | 4.822e+04 | 6.213e+04 | 32776 |
| poly | mul | 16 | ours: automatic choice | 515 | 750.8 | 136 |
| poly | mul | 16 | C int64, gcc -O3 -march=native | 141 | 148.1 | 136 |
| poly | mul | 16 | GMP Kronecker (bit packing) | 795.5 | 1267 | 136 |
| poly | mul | 16 | GMP Kronecker (mpz_import) | 779.4 | 1015 | 136 |
| poly | mul | 16 | ours: int64 kernel | 499.4 | 743.8 | 136 |
| poly | mul | 16 | Raya BigInt, Kronecker | 4.609e+04 | 4.577e+04 | 136 |
| poly | mul | 16 | reference: sorted element list (Mset) | 7.109e+08 | 9.06e+08 | 20920 |
| poly | mul | 16 | reference: Polynumber over Q | 2.59e+05 | 3.444e+05 |  |
| poly | mul | 16 | Raya BigInt, schoolbook | 1.56e+04 | 1.972e+04 | 136 |
| poly | mul | 16 | ours: byte counts, SIMD | 1154 | 4563 | 136 |
| poly | mul | 64 | ours: automatic choice | 2930 | 7568 | 520 |
| poly | mul | 64 | C int64, gcc -O3 -march=native | 1071 | 1157 | 520 |
| poly | mul | 64 | GMP Kronecker (bit packing) | 4900 | 8402 | 520 |
| poly | mul | 64 | GMP Kronecker (mpz_import) | 3201 | 3915 | 520 |
| poly | mul | 64 | ours: int64 kernel | 5890 | 7558 | 520 |
| poly | mul | 64 | Raya BigInt, Kronecker | 1.677e+05 | 1.604e+05 | 520 |
| poly | mul | 64 | reference: Polynumber over Q | 3.977e+06 | 4.901e+06 |  |
| poly | mul | 64 | Raya BigInt, schoolbook | 2.114e+05 | 2.541e+05 | 520 |
| poly | mul | 64 | ours: byte counts, SIMD | 2856 | 2.487e+04 | 520 |
| poly | mul | 256 | ours: automatic choice | 1.223e+04 | 1.127e+05 | 2056 |
| poly | mul | 256 | C int64, gcc -O3 -march=native | 1.605e+04 | 1.955e+04 | 2056 |
| poly | mul | 256 | GMP Kronecker (bit packing) | 4.919e+04 | 1.132e+05 | 2056 |
| poly | mul | 256 | GMP Kronecker (mpz_import) | 1.894e+04 | 2.333e+04 | 2056 |
| poly | mul | 256 | ours: int64 kernel | 9.854e+04 | 1.126e+05 | 2056 |
| poly | mul | 256 | Raya BigInt, Kronecker | 7.326e+05 | 7.429e+05 | 2056 |
| poly | mul | 256 | reference: Polynumber over Q | 6.382e+07 | 8.029e+07 |  |
| poly | mul | 256 | Raya BigInt, schoolbook | 3.539e+06 | 4.147e+06 | 2056 |
| poly | mul | 256 | ours: byte counts, SIMD | 1.225e+04 | 2.716e+05 | 2056 |
| poly | mul | 1024 | ours: automatic choice | 8.427e+04 | 1.72e+06 | 8200 |
| poly | mul | 1024 | C int64, gcc -O3 -march=native | 2.518e+05 | 3.197e+05 | 8200 |
| poly | mul | 1024 | GMP Kronecker (bit packing) | 6.99e+05 | 1.686e+06 | 8200 |
| poly | mul | 1024 | GMP Kronecker (mpz_import) | 9.708e+04 | 1.161e+05 | 8200 |
| poly | mul | 1024 | ours: int64 kernel | 1.413e+06 | 1.72e+06 | 8200 |
| poly | mul | 1024 | Raya BigInt, Kronecker | 2.998e+06 | 2.99e+06 | 8200 |
| poly | mul | 1024 | Raya BigInt, schoolbook | 5.018e+07 | 5.968e+07 | 8200 |
| poly | mul | 1024 | ours: byte counts, SIMD | 8.726e+04 | 3.879e+06 | 8200 |
| poly | mul | 4096 | ours: automatic choice | 9.537e+05 | 2.716e+07 | 32776 |
| poly | mul | 4096 | C int64, gcc -O3 -march=native | 4.271e+06 | 6.137e+06 | 32776 |
| poly | mul | 4096 | GMP Kronecker (bit packing) | 1.054e+07 | 2.706e+07 | 32776 |
| poly | mul | 4096 | GMP Kronecker (mpz_import) | 5.419e+05 | 6.091e+05 | 32776 |
| poly | mul | 4096 | ours: int64 kernel | 2.209e+07 | 2.713e+07 | 32776 |
| poly | mul | 4096 | Raya BigInt, Kronecker | 1.663e+07 | 1.935e+07 | 32776 |
| poly | mul | 4096 | ours: byte counts, SIMD | 9.566e+05 | 5.549e+07 | 32776 |
| polybig | add | 16 | ours: int64 counts | 228.9 | 310 | 136 |
| polybig | add | 64 | ours: int64 counts | 802 | 1035 | 520 |
| polybig | add | 256 | ours: int64 counts | 3038 | 3963 | 2056 |
| polybig | add | 1024 | ours: int64 counts | 1.216e+04 | 1.578e+04 | 8200 |
| polybig | mul | 16 | ours: automatic choice | 1.541e+04 | 1.97e+04 | 136 |
| polybig | mul | 16 | GMP Kronecker (bit packing) | 1487 | 2456 | 136 |
| polybig | mul | 16 | GMP Kronecker (mpz_import) | 2080 | 2712 | 136 |
| polybig | mul | 16 | Raya BigInt, Kronecker | 1.115e+05 | 1.159e+05 | 136 |
| polybig | mul | 16 | reference: Polynumber over Q | 2.503e+05 | 3.33e+05 |  |
| polybig | mul | 16 | Raya BigInt, schoolbook | 1.498e+04 | 1.971e+04 | 136 |
| polybig | mul | 64 | ours: automatic choice | 2.199e+05 | 2.726e+05 | 520 |
| polybig | mul | 64 | GMP Kronecker (bit packing) | 1.338e+04 | 2.603e+04 | 520 |
| polybig | mul | 64 | GMP Kronecker (mpz_import) | 1.017e+04 | 1.224e+04 | 520 |
| polybig | mul | 64 | Raya BigInt, Kronecker | 4.236e+05 | 4.473e+05 | 520 |
| polybig | mul | 64 | reference: Polynumber over Q | 3.705e+06 | 4.807e+06 |  |
| polybig | mul | 64 | Raya BigInt, schoolbook | 2.146e+05 | 2.732e+05 | 520 |
| polybig | mul | 256 | ours: automatic choice | 1.785e+06 | 1.914e+06 | 2056 |
| polybig | mul | 256 | GMP Kronecker (bit packing) | 1.579e+05 | 3.656e+05 | 2056 |
| polybig | mul | 256 | GMP Kronecker (mpz_import) | 5.956e+04 | 7.063e+04 | 2056 |
| polybig | mul | 256 | Raya BigInt, Kronecker | 1.804e+06 | 1.914e+06 | 2056 |
| polybig | mul | 256 | reference: Polynumber over Q | 5.497e+07 | 7.574e+07 |  |
| polybig | mul | 256 | Raya BigInt, schoolbook | 3.511e+06 | 4.374e+06 | 2056 |
| polybig | mul | 1024 | ours: automatic choice | 9.059e+06 | 1.061e+07 | 8200 |
| polybig | mul | 1024 | GMP Kronecker (bit packing) | 2.184e+06 | 5.389e+06 | 8200 |
| polybig | mul | 1024 | GMP Kronecker (mpz_import) | 3.347e+05 | 3.747e+05 | 8200 |
| polybig | mul | 1024 | Raya BigInt, Kronecker | 9.169e+06 | 1.065e+07 | 8200 |
| polybig | mul | 1024 | Raya BigInt, schoolbook | 5.3e+07 | 6.494e+07 | 8200 |
| rat | add | 8 | double (inexact) | 1.925 | 1.621 | 8 |
| rat | add | 8 | GMP mpq | 77.72 | 103.5 | 32 |
| rat | add | 8 | ours: Rat64 value class | 99.74 | 133.5 | 16 |
| rat | add | 8 | Raya Rational over BigInt | 834.8 | 1061 |  |
| rat | add | 16 | double (inexact) | 1.925 | 1.619 | 8 |
| rat | add | 16 | GMP mpq | 85.56 | 119.2 | 32 |
| rat | add | 16 | ours: Rat64 value class | 203.5 | 246.5 | 16 |
| rat | add | 16 | Raya Rational over BigInt | 1476 | 1889 |  |
| rat | add | 30 | double (inexact) | 1.925 | 1.622 | 8 |
| rat | add | 30 | GMP mpq | 102.6 | 146.4 | 32 |
| rat | add | 30 | ours: Rat64 value class | 365.4 | 445.2 | 16 |
| rat | add | 30 | Raya Rational over BigInt | 2812 | 3591 |  |
| rat | add | 40 | double (inexact) | 1.925 | 1.622 | 8 |
| rat | add | 40 | GMP mpq | 114.4 | 168.9 | 32 |
| rat | add | 40 | Raya Rational over BigInt | 3931 | 5106 |  |
| rat | mul | 8 | double (inexact) | 1.925 | 1.945 | 8 |
| rat | mul | 8 | GMP mpq | 96.48 | 125.6 | 32 |
| rat | mul | 8 | ours: Rat64 value class | 111 | 156.2 | 16 |
| rat | mul | 8 | Raya Rational over BigInt | 1494 | 2037 |  |
| rat | mul | 16 | double (inexact) | 1.925 | 1.943 | 8 |
| rat | mul | 16 | GMP mpq | 113.8 | 158.8 | 32 |
| rat | mul | 16 | ours: Rat64 value class | 226.8 | 283.7 | 16 |
| rat | mul | 16 | Raya Rational over BigInt | 2190 | 2944 |  |
| rat | mul | 30 | double (inexact) | 1.926 | 1.943 | 8 |
| rat | mul | 30 | GMP mpq | 145.9 | 217.4 | 32 |
| rat | mul | 30 | ours: Rat64 value class | 392.8 | 480.9 | 16 |
| rat | mul | 30 | Raya Rational over BigInt | 3312 | 4338 |  |
| rat | mul | 40 | double (inexact) | 1.925 | 1.947 | 8 |
| rat | mul | 40 | GMP mpq | 168.4 | 258 | 32 |
| rat | mul | 40 | Raya Rational over BigInt | 4458 | 5876 |  |
| rat | overflow | 40 | ours: Rat64 value class | — | — |  |
| vexmul | mul | 256 | Raya BigInt | 52.56 | 62.67 | 32 |
| vexmul | mul | 256 | Raya BigInt fastMultiply | 60.87 | 71.52 | 32 |
| vexmul | mul | 256 | GMP mpz | 25.97 | 24.07 | 32 |
| vexmul | mul | 256 | ours: vexel base 2¹⁶ | 956.1 | 1294 | 128 |
| vexmul | mul | 256 | ours: vexel base 2⁸, SIMD | 2537 | 3367 | 256 |
| vexmul | mul | 1024 | Raya BigInt | 413.2 | 418.2 | 128 |
| vexmul | mul | 1024 | Raya BigInt fastMultiply | 424.7 | 429.1 | 128 |
| vexmul | mul | 1024 | GMP mpz | 208.8 | 200.5 | 128 |
| vexmul | mul | 1024 | ours: vexel base 2¹⁶ | 8276 | 9934 | 512 |
| vexmul | mul | 1024 | ours: vexel base 2⁸, SIMD | 9087 | 3.401e+04 | 1024 |
| vexmul | mul | 4096 | Raya BigInt | 5432 | 5166 | 512 |
| vexmul | mul | 4096 | Raya BigInt fastMultiply | 5456 | 5179 | 512 |
| vexmul | mul | 4096 | GMP mpz | 2112 | 2007 | 512 |
| vexmul | mul | 4096 | ours: vexel base 2¹⁶ | 9.395e+04 | 1.21e+05 | 2048 |
| vexmul | mul | 4096 | ours: vexel base 2⁸, SIMD | 4.283e+04 | 4.528e+05 | 4096 |
| vexmul | mul | 16384 | Raya BigInt | 8.368e+04 | 8.122e+04 | 2048 |
| vexmul | mul | 16384 | Raya BigInt fastMultiply | 6.339e+04 | 7.202e+04 | 2048 |
| vexmul | mul | 16384 | GMP mpz | 1.79e+04 | 1.792e+04 | 2048 |
| vexmul | mul | 16384 | ours: vexel base 2¹⁶ | 1.428e+06 | 1.77e+06 | 8192 |
| vexmul | mul | 16384 | ours: vexel base 2⁸, SIMD | 3.211e+05 | 6.912e+06 | 16384 |
| vexmul | mul | 65536 | Raya BigInt | 1.334e+06 | 1.182e+06 | 8192 |
| vexmul | mul | 65536 | Raya BigInt fastMultiply | 6.001e+05 | 5.655e+05 | 8192 |
| vexmul | mul | 65536 | GMP mpz | 1.256e+05 | 1.242e+05 | 8192 |
| vexmul | mul | 65536 | ours: vexel base 2¹⁶ | 2.235e+07 | 2.574e+07 | 32768 |
| vexmul | mul | 65536 | ours: vexel base 2⁸, SIMD | 3.999e+06 | 1.025e+08 | 65536 |
| vexsum | sum | 16 | Raya BigInt | 35.05 | 45.37 |  |
| vexsum | sum | 16 | GMP mpz | 12.38 | 14.21 | 128 |
| vexsum | sum | 16 | ours: vexel base 2¹⁶, one carry | 132.8 | 190.4 |  |
| vexsum | sum | 256 | Raya BigInt | 38.23 | 46.75 |  |
| vexsum | sum | 256 | GMP mpz | 15.14 | 16.59 | 128 |
| vexsum | sum | 256 | ours: vexel base 2¹⁶, one carry | 68.85 | 95.51 |  |
| vexsum | sum | 4096 | Raya BigInt | 36.65 | 48.74 |  |
| vexsum | sum | 4096 | GMP mpz | 15.38 | 17.31 | 128 |
| vexsum | sum | 4096 | ours: vexel base 2¹⁶, one carry | 65.19 | 92.05 |  |

</details>

## What is worth making first-class in Raya

1. **Polynumber counts (`PolyMset`).** The clearest win: exact polynomial arithmetic that beats C's scalar loop and GMP between degree about 256 and 1,024 on Graviton (C is faster below about 128, GMP above about 2,000), with automatic widening from int64 to `BigInt`. Bipolynumbers and vexel products reuse it. Next step: a subquadratic multiplication layer on top, to stay ahead of GMP past degree 2,000.
2. **Small exact rationals (`Rat64`).** 8 times faster than the BigInt rational, and the generated value-class equality is rational equality. Making it first-class needs compiler support for a small/large split (a value class cannot hold a `BigInt` today, the way `int` and `BigInt` are split), plus one more integer intrinsic.
3. **Checked count arrays for msets and maxels (`CountMset`, `DenseMaxel`).** Counts that widen instead of overflowing, with SIMD products for small counts. The measured gap to C says two compiler items would pay off more than the types themselves: an integer auto-vectoriser (today it vectorises float loops only), and SIMD lowering on x86.
4. **Packed monomial words (`PackedPoly`, `Multinumber`).** The standard fast layout for polynomials in many variables; it belongs in a computer-algebra library.
5. **Hash-consed boxes (`BoxPool`)** stay a library: they make Wildberger's nested boxes usable at real sizes, but they are slower for tiny boxes.

**Not worth it:** tallies (unary naturals) and base-2ᵏ vexels as number types. In both cases `int` and `BigInt` are already the compressed, faster form.

## Sources

- N J Wildberger, *Math Foundations* lectures 1 to 238 and *Algebraic Calculus One*, YouTube. The 44 lectures used are listed below; each citation above links to the moment in the video.
- Measurements: AWS Fargate, 30 November 2026, Raya 0.4.0, C (gcc -O3 -march=native) and GMP 6.3 on Ubuntu 24.04.

1. 2009-01-29 · [What is a number? · Arithmetic and Geometry Math Foundations 1 · N J Wildberger](https://youtu.be/91c5Ti6Ddio)
2. 2009-01-30 · [Arithmetic with numbers · Arithmetic and Geometry Math Foundations 2 · N J Wildberger](https://youtu.be/-96tlu_sShM)
3. 2009-02-03 · [Laws of Arithmetic · Arithmetic and Geometry Math Foundations 3 · N J Wildberger](https://youtu.be/ScTJRrg8ZfU)
4. 2009-02-16 · [Fractions · Arithmetic and Geometry Math Foundations 9 · N J Wildberger](https://youtu.be/50-GsMX7pjQ)
5. 2009-02-16 · [Arithmetic with fractions · Arithmetic and Geometry Math Foundations 10 · N J Wildberger](https://youtu.be/5PxUNiHaOLA)
6. 2009-03-10 · [Introducing the integers · Arithmetic and Geometry Math Foundations 12 · N J Wildberger](https://youtu.be/YDBLXCFrihc)
7. 2009-03-10 · [Rational numbers · Arithmetic and Geometry Math Foundations 13 · N J Wildberger](https://youtu.be/MDMG9Ljb8l0)
8. 2009-03-18 · [Extremely big numbers · Arithmetic and Geometry Math Foundations 17 · N J Wildberger](https://youtu.be/wPEYoW0Mj1U)
9. 2010-05-03 · [Polynomials and polynumbers · Arithmetic and Geometry Math Foundations 57 · N J Wildberger](https://youtu.be/-Ad6pYjCAmg)
10. 2010-05-06 · [Arithmetic with positive polynumbers · Arithmetic and Geometry Math Foundations 58 · N J Wildberger](https://youtu.be/UMWbb-WAPsk)
11. 2010-05-17 · [What exactly is a polynomial? · Arithmetic and Geometry Math Foundations 60 · N J Wildberger](https://youtu.be/Sbet5GhqmyI)
12. 2010-11-16 · [Arithmetic with integral polynumbers · Arithmetic and Geometry Math Foundations 62 · N J Wildberger](https://youtu.be/1gsdsxMpdvo)
13. 2011-12-29 · [Row and column polynumbers · Arithmetic and Geometry Math Foundations 65 · N J Wildberger](https://youtu.be/_9FvrO1JTTI)
14. 2012-01-01 · [Laurent polynumbers (the New Years Day lecture) · Arithmetic and Geometry Math Foundations 68](https://youtu.be/S5E5Hcp7BjE)
15. 2015-08-09 · [Fun with lists, ordered sets, multisets I Data Structures in Mathematics Math Foundations 152](https://youtu.be/oW_285UcITw)
16. 2015-08-16 · [Fun with lists, multisets + sets II · Data structures in Mathematics Math Foundations 153](https://youtu.be/76BGcegdj_g)
17. 2015-08-23 · [Fun with lists, multisets and sets III · Data Structures in Mathematics Math Foundations 154](https://youtu.be/alMiaIbxNV4)
18. 2015-09-07 · [The realm of natural number multisets · Data structures in Mathematics Math Foundations 156](https://youtu.be/L_EwOl9YPD0)
19. 2015-09-13 · [The algebra of natural number multisets · Data structures in Mathematics Math Foundation 157](https://youtu.be/WoWGfjYv-cQ)
20. 2015-12-29 · [Fun with lists, multisets and sets IV · Data structures in Mathematics Math Foundations 161](https://youtu.be/wyp3ooNUlEQ)
21. 2016-02-07 · [Maxel theory: new thinking about matrices I Data Structures in Mathematics Math Foundations 166](https://youtu.be/rL2GKPmTO5Y)
22. 2016-02-21 · [Maxel algebra! I · Data structures in Mathematics Math Foundations 169 · NJ Wildberger](https://youtu.be/F3jknkKAIv4)
23. 2016-03-05 · [Singletons, vexels, and the rank of a maxel I Data structures in Mathematics Math Foundations 171](https://youtu.be/BzMT1m8b-QM)
24. 2016-03-19 · [A disruptive view of big number arithmetic · Data structures in Mathematics Math Foundations 173](https://youtu.be/B57eecnwMGY)
25. 2016-06-18 · [Multisets and a new framework for arithmetic · Data Structures Math Foundations 187](https://youtu.be/vZ5ItJkfLy4)
26. 2016-07-09 · [Numbers, polynumbers and arithmetic with vexels I · Data Structures Math Foundations 190](https://youtu.be/OFzl37nX58A)
27. 2016-07-16 · [Numbers, polynumbers, and arithmetic with vexels II · Data Structures in Math Foundations 191](https://youtu.be/gl-9c-Fy6Ao)
28. 2016-07-24 · [Arithmetic with base 2 vexels · Data Structures in Mathematics Math Foundations 192](https://youtu.be/1pmOunT4zi8)
29. 2016-10-22 · [Negative numbers, msets, and modern physics · Data Structures in Mathematics Math Foundations 205](https://youtu.be/mDTsu_PNyIE)
30. 2016-10-29 · [A new trichotomy to set up integers · Data structures in Mathematics Math Foundations 206](https://youtu.be/SZmlo49D1NY)
31. 2016-11-05 · [Integral vectors and matrices via vexels and maxels I · Data structures Math Foundations 207](https://youtu.be/rP6WqkXm8k8)
32. 2016-11-26 · [A broad canvas: algebra with maxels from integers · Data Structures Math Foundations 209](https://youtu.be/k0UWbzz-vWU)
33. 2016-12-18 · [The anti operation in mathematics · Data structures in Mathematics Math Foundations 212](https://youtu.be/3oxOHu_QwEc)
34. 2017-12-09 · [Vexels and Polynumbers via Multisets · Algebraic Calculus One · Wild Egg](https://youtu.be/E80wXXy09S4)
35. 2018-02-17 · [Bi Polynumbers and Tangents to Algebraic Curves · Algebraic Calculus One · Wild Egg](https://youtu.be/GkXd6VXQM-I)
36. 2022-12-17 · [A multiset approach to arithmetic · Math Foundations 227 · N J Wildberger](https://youtu.be/4xoF2SRp194)
37. 2022-12-25 · [The big step from polynumbers to multinumbers!! · Math Foundations 228 · N J Wildberger](https://youtu.be/CScJqApRPZg)
38. 2022-12-31 · [The operation of caret / exponentiation (new!) via multisets · Math Foundations 229 · N J Wildberger](https://youtu.be/TqKacqHS-fA)
39. 2023-01-08 · [Multiset arithmetic via trees · Math Foundations 230 · N J Wildberger](https://youtu.be/62mY0kRQgsg)
40. 2023-01-30 · [Negatives numbers from anti msets · Math Foundations 231 · N J Wildberger](https://youtu.be/KQ1o_NYhQNA)
41. 2023-03-14 · [More arithmetic with negative msets · Math Foundations 232 · N J Wildberger](https://youtu.be/5Rr-ZT6A7cw)
42. 2023-08-13 · [Towards a New Arithmetic !!! with msets / boxes · Box Arithmetic 1 MF226 · N J Wildberger](https://youtu.be/JIgwMLiU6VE)
43. 2023-09-03 · [Introducing (finally!) Box Arithmetic · Math Foundations 237 · N J Wildberger](https://youtu.be/Im7nYgvZ9Q0)
44. 2023-10-15 · [Box Arithmetic with Polynumbers · Math Foundations 238 · N J Wildberger](https://youtu.be/QsoIqf_wo3g)

---

Figures © 2026 Samario Torres, Riptide, licensed under CC BY 4.0. Raya is open source; see [riptidecompute.com/support](https://riptidecompute.com/support).
