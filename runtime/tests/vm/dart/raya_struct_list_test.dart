// Raya (SP-005) guarding test: StructList<C> of a @pragma('raya:value') class
// stores the fields inline in C layout in AOT (and is a List of objects in
// JIT); reads, writes, nesting, float32 fields, bounds, FFI memory.

import 'raya:ffi';
import 'raya:typed_data';

import 'package:expect/expect.dart';
import 'package:ffi/ffi.dart';

import 'raya_struct_list_lib.dart';
import 'use_flag_test_helper.dart' show isAOTRuntime;

@pragma('raya:value')
final class V3 {
  const V3(this.x, this.y, this.z);
  final double x, y, z;
  V3 operator +(V3 o) => V3(x + o.x, y + o.y, z + o.z);
  @override
  bool operator ==(Object o) => o is V3 && o.x == x && o.y == y && o.z == z;
  @override
  int get hashCode => Object.hash(x, y, z);
  @override
  String toString() => 'V3($x, $y, $z)';
}

// struct P { V3 pos; V3 vel; bool alive; int64_t id; }: 64 bytes.
@pragma('raya:value')
final class P {
  const P(this.pos, this.vel, this.alive, this.id);
  final V3 pos, vel;
  final bool alive;
  final int id;
  @override
  bool operator ==(Object o) => o is P && o.pos == pos && o.vel == vel && o.alive == alive && o.id == id;
  @override
  int get hashCode => Object.hash(pos, vel, alive, id);
}

// struct F { float x, y, z; }: 12 bytes, 4-byte aligned.
@pragma('raya:value')
final class F {
  const F(this.x, this.y, this.z);
  @pragma('raya:f32')
  final double x;
  @pragma('raya:f32')
  final double y;
  @pragma('raya:f32')
  final double z;
}

// struct S { float32x4 v; double w; }: 32 bytes, 16-byte aligned.
@pragma('raya:value')
final class S {
  S(this.v, this.w);
  final Float32x4 v;
  final double w;
}

// Not a value class: stays a List of objects.
final class Plain {
  const Plain(this.x);
  final double x;
}

StructList<T> makeGeneric<T extends Object>(int n, T fill) => StructList<T>.filled(n, fill);

void testBasics() {
  final l = StructList<V3>.filled(4, const V3(1, 2, 3));
  Expect.equals(4, l.length);
  Expect.equals(const V3(1, 2, 3), l[3]);
  l[2] = const V3(4, 5, 6);
  Expect.equals(const V3(4, 5, 6), l[2]);
  Expect.equals(const V3(1, 2, 3), l[1]);
  l[0] = l[2] + l[1];
  Expect.equals(const V3(5, 7, 9), l[0]);
  Expect.throws<RangeError>(() => l[4]);
  Expect.throws<RangeError>(() => l[-1]);
  Expect.throws<RangeError>(() => l[4] = const V3(0, 0, 0));
  Expect.equals(0, StructList<V3>.filled(0, const V3(0, 0, 0)).length);
}

void testNested() {
  final l = StructList<P>.filled(3, const P(V3(1, 2, 3), V3(4, 5, 6), true, 7));
  Expect.equals(const P(V3(1, 2, 3), V3(4, 5, 6), true, 7), l[1]);
  l[1] = const P(V3(-1, -2, -3), V3(0, 0, 0), false, 1 << 40);
  final p = l[1];
  Expect.equals(const V3(-1, -2, -3), p.pos);
  Expect.isFalse(p.alive);
  Expect.equals(1 << 40, p.id);
  Expect.isTrue(l[2].alive);
}

void testF32AndSimd() {
  final f = StructList<F>.filled(2, const F(0.1, 0.2, 0.3));
  if (isAOTRuntime) {
    Expect.equals((Float32List(1)..[0] = 0.1)[0], f[1].x); // stored as float32
  } else {
    Expect.equals(0.1, f[1].x);
  }
  final s = StructList<S>.filled(2, S(Float32x4(1, 2, 3, 4), 5));
  s[1] = S(Float32x4(5, 6, 7, 8), 9);
  Expect.equals(6.0, s[1].v.y);
  Expect.equals(9.0, s[1].w);
  Expect.equals(4.0, s[0].v.w);
}

void testObjectBacked() {
  final g = makeGeneric(2, const V3(1, 1, 1)); // T unknown at the call site
  g[1] = const V3(2, 2, 2);
  Expect.equals(const V3(2, 2, 2), g[1]);
  Expect.isNull(g.bytes);
  final o = StructList<Plain>.filled(2, const Plain(1));
  Expect.isNull(o.bytes);
  Expect.equals(-1, StructList.sizeOf<Plain>());
}

void testLayout() {
  if (!isAOTRuntime) {
    Expect.isNull(StructList<V3>.filled(1, const V3(0, 0, 0)).bytes);
    Expect.equals(-1, StructList.sizeOf<V3>());
    Expect.throws<UnsupportedError>(() => StructList<V3>.fromBytes(Uint8List(24)));
    return;
  }
  Expect.equals(24, StructList.sizeOf<V3>());
  Expect.equals(64, StructList.sizeOf<P>());
  Expect.equals(12, StructList.sizeOf<F>());
  Expect.equals(32, StructList.sizeOf<S>());

  final l = StructList<P>.filled(2, const P(V3(1, 2, 3), V3(4, 5, 6), true, 7));
  l[1] = const P(V3(10, 20, 30), V3(40, 50, 60), false, -9);
  final bytes = l.bytes!;
  Expect.equals(128, bytes.lengthInBytes);
  final d = ByteData.sublistView(bytes);
  Expect.equals(1.0, d.getFloat64(0, Endian.host));
  Expect.equals(6.0, d.getFloat64(40, Endian.host));
  Expect.equals(1, d.getUint8(48));
  Expect.equals(7, d.getInt64(56, Endian.host));
  Expect.equals(10.0, d.getFloat64(64, Endian.host));
  Expect.equals(0, d.getUint8(64 + 48));
  Expect.equals(-9, d.getInt64(64 + 56, Endian.host));

  final f = StructList<F>.filled(2, const F(1.5, 2.5, 3.5));
  Expect.equals(2.5, ByteData.sublistView(f.bytes!).getFloat32(16, Endian.host));

  Expect.throws<ArgumentError>(() => StructList<V3>.fromBytes(Uint8List(25)));
  Expect.throws<ArgumentError>(() => StructList<V3>.fromBytes(Uint8List.sublistView(Uint8List(32), 4, 28)));
}

@Native<Pointer<Void> Function(Pointer<Uint8>, Pointer<Uint8>, Size)>(symbol: 'memcpy', isLeaf: true)
external Pointer<Void> _memcpy(Pointer<Uint8> dst, Pointer<Uint8> src, int n);

void testNativeMemory() {
  if (!isAOTRuntime) return;
  const n = 5;
  final size = StructList.sizeOf<V3>();
  final mem = calloc<Uint8>(n * size);
  try {
    final l = StructList<V3>.fromBytes(mem.asTypedList(n * size));
    Expect.equals(n, l.length);
    l[3] = const V3(7, 8, 9);
    // Native code sees a C array of struct { double x, y, z; }.
    Expect.equals(8.0, mem.cast<Double>()[3 * 3 + 1]);
    mem.cast<Double>()[4 * 3 + 2] = 42;
    Expect.equals(42.0, l[4].z);

    // Hand the array to C without copying: Uint8List.address in a leaf call.
    final copy = StructList<V3>.filled(n, const V3(0, 0, 0));
    _memcpy(copy.bytes!.address, l.bytes!.address, n * size);
    Expect.equals(const V3(7, 8, 9), copy[3]);
  } finally {
    calloc.free(mem);
  }
}

@pragma('vm:never-inline')
double integrate(StructList<P> l, int steps) {
  for (var s = 0; s < steps; s++) {
    for (var i = 0; i < l.length; i++) {
      final p = l[i];
      l[i] = P(p.pos + p.vel, p.vel, p.alive, p.id);
    }
  }
  var sum = 0.0;
  for (var i = 0; i < l.length; i++) {
    sum += l[i].pos.x + l[i].pos.y + l[i].pos.z;
  }
  return sum;
}

void testLoop() {
  final l = StructList<P>.filled(100, const P(V3(0, 0, 0), V3(1, 2, 3), true, 0));
  Expect.equals(100 * 10 * 6.0, integrate(l, 10));
}

void main() {
  testBasics();
  testNested();
  testF32AndSimd();
  testObjectBacked();
  testLayout();
  testNativeMemory();
  testLoop();
}
