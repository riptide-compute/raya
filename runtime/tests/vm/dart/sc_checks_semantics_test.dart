// Splart (SP-006) guarding test: loop versioning and check combining never
// change what a program observes. Every out-of-range access still throws the
// same RangeError (same index, same length), in the same iteration, after the
// same side effects. Runs in JIT (no SP-006) and AOT (SP-006): the expectations
// are absolute, so both modes must agree.

import 'dart:typed_data';

import 'package:expect/expect.dart';

// Runs [body] and returns the RangeError it throws (or fails). Typed data
// throws RangeError.range(index, 0, length - 1), lists an IndexError; both
// report the index and end == length - 1.
RangeError expectIndexError(void Function() body) {
  try {
    body();
  } on RangeError catch (e) {
    return e;
  }
  Expect.fail('expected a RangeError');
  throw 'unreachable';
}

void expectIndex(RangeError e, int index, int length) {
  Expect.equals(index, e.invalidValue, 'index');
  Expect.equals(length - 1, e.end, 'end');
}

// --- A. Two lists, one loop bound ----------------------------------------

@pragma('vm:never-inline')
void copyScaled(Float32List src, Float32List dst, int n) {
  for (var i = 0; i < n; i++) {
    dst[i] = src[i] * 2;
  }
}

void testCopy() {
  final src = Float32List.fromList([1, 2, 3, 4, 5, 6]);
  // In range: the fast version.
  var dst = Float32List(6);
  copyScaled(src, dst, 6);
  Expect.listEquals([2, 4, 6, 8, 10, 12], dst);
  // dst too short: throws at i == 4, after writing dst[0..3].
  dst = Float32List(4);
  expectIndex(expectIndexError(() => copyScaled(src, dst, 6)), 4, 4);
  Expect.listEquals([2, 4, 6, 8], dst);
  // src too short: dst[0..5] written, src[6] throws.
  dst = Float32List(8);
  expectIndex(expectIndexError(() => copyScaled(src, dst, 8)), 6, 6);
  Expect.listEquals([2, 4, 6, 8, 10, 12, 0, 0], dst);
  // No iterations.
  copyScaled(src, Float32List(0), 0);
  copyScaled(src, Float32List(0), -5);
}

// --- B. Strided (AoS) index, negative start --------------------------------

@pragma('vm:never-inline')
void bumpStrided(Float32List a, int start, int n) {
  for (var i = start; i < n; i++) {
    a[8 * i + 5] += 1;
    a[8 * i] += 2;
  }
}

void testStrided() {
  var a = Float32List(32); // 4 records of 8
  bumpStrided(a, 0, 4);
  for (var r = 0; r < 4; r++) {
    Expect.equals(2, a[8 * r]);
    Expect.equals(1, a[8 * r + 5]);
  }
  // Record 3 is the last one: i == 4 reads index 37 first.
  a = Float32List(32);
  expectIndex(expectIndexError(() => bumpStrided(a, 0, 5)), 37, 32);
  Expect.equals(2, a[24]);
  Expect.equals(1, a[29]);
  // Negative start: the first access is index -3.
  a = Float32List(32);
  expectIndex(expectIndexError(() => bumpStrided(a, -1, 2)), -3, 32);
  Expect.equals(0, a.reduce((x, y) => x + y));
  // A list whose length isn't a multiple of 8: index 37 < 38, then 32 < 38,
  // then i == 5: index 45.
  a = Float32List(38);
  expectIndex(expectIndexError(() => bumpStrided(a, 0, 6)), 45, 38);
  Expect.equals(1, a[37]);
  Expect.equals(2, a[32]);
}

// --- C. Nested loops: partial work of earlier outer iterations stays --------

@pragma('vm:never-inline')
void nested(Int32List a, Int32List b, int steps, int n) {
  for (var s = 0; s < steps; s++) {
    for (var i = 0; i < n; i++) {
      a[i] += s + 1;
      b[i] += 1;
    }
  }
}

void testNested() {
  var a = Int32List(5), b = Int32List(5);
  nested(a, b, 3, 5);
  Expect.listEquals([6, 6, 6, 6, 6], a);
  Expect.listEquals([3, 3, 3, 3, 3], b);
  // b is short: the first outer iteration throws at i == 3 after a[3] += 1.
  a = Int32List(5);
  b = Int32List(3);
  expectIndex(expectIndexError(() => nested(a, b, 3, 5)), 3, 3);
  Expect.listEquals([1, 1, 1, 1, 0], a);
  Expect.listEquals([1, 1, 1], b);
}

// --- D. Values computed in the loop and used after it -----------------------

@pragma('vm:never-inline')
(double, int) sumAndCount(Float64List a, Float64List w, int n) {
  var sum = 0.0;
  var count = 0;
  for (var i = 0; i < n; i++) {
    sum += a[i] * w[i];
    if (a[i] > 1) count++;
  }
  return (sum + count, count);
}

void testExitValues() {
  final a = Float64List.fromList([0.5, 2, 3, 0.25]);
  final w = Float64List.fromList([2, 1, 1, 4]);
  final r = sumAndCount(a, w, 4);
  Expect.equals(1 + 2 + 3 + 1 + 2, r.$1);
  Expect.equals(2, r.$2);
  expectIndex(expectIndexError(() => sumAndCount(a, Float64List(2), 4)), 2, 2);
}

// --- E. Huge or wrapping bounds and offsets --------------------------------

@pragma('vm:never-inline')
int sumOffset(Int64List a, int offset, int n) {
  var s = 0;
  for (var i = 0; i < n; i++) {
    s += a[i + offset];
  }
  return s;
}

void testHugeBounds() {
  final a = Int64List.fromList([1, 2, 3, 4]);
  Expect.equals(10, sumOffset(a, 0, 4));
  Expect.equals(5, sumOffset(a, 1, 2));
  // A huge trip count still stops at the first bad index.
  expectIndex(expectIndexError(() => sumOffset(a, 0, 1 << 62)), 4, 4);
  // A huge offset: the first index is already out of range.
  expectIndex(expectIndexError(() => sumOffset(a, 1 << 50, 2)), 1 << 50, 4);
  // An offset that makes i + offset wrap around.
  const maxInt = 0x7FFFFFFFFFFFFFFF;
  expectIndex(expectIndexError(() => sumOffset(a, maxInt, 3)), maxInt, 4);
  expectIndex(expectIndexError(() => sumOffset(a, -1, 3)), -1, 4);
  // A large coefficient (not versioned) still checks.
  expectIndex(expectIndexError(() => strided40(a, 3)), 1 << 40, 4);
}

@pragma('vm:never-inline')
int strided40(Int64List a, int n) {
  var s = 0;
  for (var i = 0; i < n; i++) {
    s += a[i * (1 << 40)];
  }
  return s;
}

// --- F. Check combining: the first failing index in program order ----------

@pragma('vm:never-inline')
double gather3(Float32List table, Uint8List idx, int n) {
  var s = 0.0;
  for (var i = 0; i < n; i++) {
    final m = idx[i] * 4;
    s += table[m + 1] + table[m + 3] * 2 + table[m] * 3;
  }
  return s;
}

void testCombined() {
  final table = Float32List.fromList(List.generate(16, (i) => i.toDouble()));
  final idx = Uint8List.fromList([0, 1, 2, 3]);
  // m = 0, 4, 8, 12: sum over m of (m+1) + 2(m+3) + 3m = 6m + 7.
  Expect.equals(6.0 * 24 + 28, gather3(table, idx, 4));
  // Table of 13: m = 12 reads 13 first (program order), not 15.
  expectIndex(expectIndexError(() => gather3(table.sublist(0, 13), idx, 4)), 13, 13);
  // Table of 15: m + 1 = 13 is fine, m + 3 = 15 fails.
  expectIndex(expectIndexError(() => gather3(table.sublist(0, 15), idx, 4)), 15, 15);
  // Table of 12: m = 12, index 13 fails before 15 and 12.
  expectIndex(expectIndexError(() => gather3(table.sublist(0, 12), idx, 4)), 13, 12);
  // An index table entry that is out of range for any table.
  final bad = Uint8List.fromList([0, 200]);
  expectIndex(expectIndexError(() => gather3(table, bad, 2)), 801, 16);
}

// A store between two checks on the same base: it must happen before the
// second check throws.
@pragma('vm:never-inline')
void storeBetween(Int32List a, Uint8List idx) {
  for (var i = 0; i < idx.length; i++) {
    final m = idx[i];
    a[m] = 7;
    a[m + 5] = 9;
  }
}

void testStoreBetween() {
  final a = Int32List(8);
  expectIndex(expectIndexError(() => storeBetween(a, Uint8List.fromList([0, 3]))), 8, 8);
  Expect.listEquals([7, 0, 0, 7, 0, 9, 0, 0], a);
}

// --- G. Views with offsets, lists in fields --------------------------------

class Soa {
  final Float32List x, y;
  Soa(this.x, this.y);
}

@pragma('vm:never-inline')
void integrate(Soa p, Float32List vx, int n) {
  final x = p.x, y = p.y;
  for (var i = 0; i < n; i++) {
    x[i] += vx[i];
    y[i] -= vx[i];
  }
}

void testViews() {
  final buffer = Float32List(16).buffer;
  final x = Float32List.view(buffer, 8, 4); // floats 2..5
  final y = Float32List.view(buffer, 24, 6); // floats 6..11
  final vx = Float32List.fromList([1, 1, 1, 1, 1, 1]);
  integrate(Soa(x, y), vx, 4);
  Expect.listEquals([1, 1, 1, 1], x);
  Expect.listEquals([-1, -1, -1, -1, 0, 0], y);
  expectIndex(expectIndexError(() => integrate(Soa(x, y), vx, 6)), 4, 4);
  Expect.listEquals([2, 2, 2, 2], x);
  Expect.listEquals([-2, -2, -2, -2, 0, 0], y);
  // The view never wrote outside its window.
  final all = Float32List.view(buffer);
  Expect.equals(0, all[0] + all[1] + all[12] + all[13] + all[14] + all[15]);
}

@pragma('vm:never-inline')
void simdScale(Float32x4List v, Float32x4List out, int n) {
  final s = Float32x4.splat(2);
  for (var i = 0; i < n; i++) {
    out[i] = v[i] * s;
  }
}

void testSimd() {
  final v = Float32x4List(4);
  for (var i = 0; i < 4; i++) {
    v[i] = Float32x4.splat(i.toDouble());
  }
  final out = Float32x4List(3);
  expectIndex(expectIndexError(() => simdScale(v, out, 4)), 3, 3);
  Expect.equals(4, out[2].x);
}

// --- G2. A constant loop with a step of 4 (frustum planes) -------------------

@pragma('vm:never-inline')
int planes(Float32List pl, Float32List xs, Int32List hits, int n) {
  var count = 0;
  for (var i = 0; i < n; i++) {
    final x = xs[i];
    for (var p = 0; p < 24; p += 4) {
      if (pl[p] * x + pl[p + 1] + pl[p + 2] + pl[p + 3] >= 0) {
        hits[p >> 2]++;
        count++;
      }
    }
  }
  return count;
}

void testPlanes() {
  final pl = Float32List(24)..fillRange(0, 24, 1);
  final xs = Float32List.fromList([1, 2, 3]);
  var hits = Int32List(6);
  Expect.equals(18, planes(pl, xs, hits, 3));
  Expect.listEquals([3, 3, 3, 3, 3, 3], hits);
  // 22 floats: plane 5 reads index 22 after planes 0..4 counted for x = 1.
  hits = Int32List(6);
  expectIndex(expectIndexError(() => planes(pl.sublist(0, 22), xs, hits, 3)), 22, 22);
  Expect.listEquals([1, 1, 1, 1, 1, 0], hits);
}

// --- H. Loops that versioning leaves alone still check ----------------------

@pragma('vm:never-inline')
int withBreak(Int32List a, int n) {
  var s = 0;
  for (var i = 0; i < n; i++) {
    if (a[i] < 0) break;
    s += a[i];
  }
  return s;
}

@pragma('vm:never-inline')
int countDown(Int32List a, int n) {
  var s = 0;
  for (var i = n - 1; i >= 0; i--) {
    s += a[i];
  }
  return s;
}

@pragma('vm:never-inline')
int triangle(Int32List a, int n) {
  var s = 0;
  for (var i = 0; i < n; i++) {
    for (var j = 0; j < i; j++) {
      s += a[j];
    }
  }
  return s;
}

void testOthers() {
  final a = Int32List.fromList([1, 2, 3, -1, 5]);
  Expect.equals(6, withBreak(a, 5));
  expectIndex(expectIndexError(() => withBreak(Int32List.fromList([1, 2]), 3)), 2, 2);
  Expect.equals(10, countDown(a, 5));
  expectIndex(expectIndexError(() => countDown(a, 6)), 5, 5);
  Expect.equals(1 + (1 + 2) + (1 + 2 + 3), triangle(a, 4));
  expectIndex(expectIndexError(() => triangle(a, 7)), 5, 5);
}

// --- I. Generic lists (covariant stores are still checked) ------------------

@pragma('vm:never-inline')
void fillAll<T>(List<T> l, T value, int n) {
  for (var i = 0; i < n; i++) {
    l[i] = value;
  }
}

void testGeneric() {
  final l = List<num>.filled(3, 0);
  fillAll<num>(l, 1.5, 3);
  Expect.listEquals([1.5, 1.5, 1.5], l);
  expectIndex(expectIndexError(() => fillAll<num>(l, 2, 4)), 3, 3);
  final List<num> ints = List<int>.filled(2, 0);
  Expect.throwsTypeError(() => fillAll<num>(ints, 1.5, 2));
}

void main() {
  for (var round = 0; round < 3; round++) {
    testCopy();
    testStrided();
    testNested();
    testExitValues();
    testHugeBounds();
    testCombined();
    testStoreBetween();
    testViews();
    testSimd();
    testPlanes();
    testOthers();
    testGeneric();
  }
}
