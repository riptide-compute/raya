// Raya (SP-002, B3 #1097) guarding test: value classes have no identity.
// The front end generates field-wise `==` and `hashCode` (lane-wise for SIMD
// fields) when a value class declares neither, and compiles `identical` on
// value-class static types as `==`. Values that escape into lists, maps,
// closures, other isolates and FFI handles stay equal to what flowed in. Runs
// in JIT and AOT (where RayaValuePhiSplitting re-allocates escaping values).

import 'raya:ffi';
import 'raya:isolate';
import 'raya:typed_data';

import 'package:expect/expect.dart';

import 'dylib_utils.dart';

@pragma('raya:value')
final class P3 {
  const P3(this.x, this.y, this.z);
  final double x, y, z;
  P3 operator +(P3 o) => P3(x + o.x, y + o.y, z + o.z);
}

// Every allowed field type, SIMD included.
@pragma('raya:value')
final class Mixed {
  const Mixed(this.i, this.d, this.n, this.b, this.s, this.f4, this.f2,
      this.i4, this.p, this.maybe);
  final int i;
  final double d;
  final num n;
  final bool b;
  final String s;
  final Float32x4 f4;
  final Float64x2 f2;
  final Int32x4 i4;
  final P3 p;
  final int? maybe;
}

Mixed mixed(double lane, {int? maybe = 1}) => Mixed(1, 2.5, 3, true, 's',
    Float32x4(lane, 2, 3, 4), Float64x2(lane, 6), Int32x4(7, 8, 9, 10),
    const P3(1, 2, 3), maybe);

@pragma('vm:never-inline')
P3 sum(int n) {
  var p = const P3(0, 0, 0);
  for (var i = 0; i < n; i++) {
    p = p + const P3(1, 2, 3);
  }
  return p;
}

final List<Object> sink = [];

@pragma('vm:never-inline')
void escape(Object o) => sink.add(o);

int order = 0;
@pragma('vm:never-inline')
P3 tagged(int tag) {
  Expect.equals(tag, order++);
  return P3(tag.toDouble(), 0, 0);
}

final passObjectToC = dlopenPlatformSpecific('ffi_test_functions')
    .lookupFunction<Handle Function(Handle), Object Function(Object)>(
        'PassObjectToC');

void main() async {
  // Generated == and hashCode, including SIMD lanes (whose own == is
  // identity) and null.
  Expect.equals(mixed(1), mixed(1));
  Expect.equals(mixed(1).hashCode, mixed(1).hashCode);
  Expect.notEquals(mixed(1), mixed(2));
  Expect.notEquals(mixed(1), mixed(1, maybe: null));
  Expect.equals(mixed(1, maybe: null), mixed(1, maybe: null));
  Expect.notEquals(mixed(1), const P3(1, 2, 3));
  Expect.isFalse(mixed(1) == (Object() as dynamic));

  // A loop-carried value (split in AOT) is equal to a fresh one, and
  // identical() on value-class static types is ==.
  final p = sum(4);
  Expect.equals(const P3(4, 8, 12), p);
  Expect.isTrue(identical(p, const P3(4, 8, 12)));
  Expect.isTrue(identical(const P3(4, 8, 12), p));
  Expect.isFalse(identical(p, const P3(4, 8, 13)));
  Expect.equals(const P3(4, 8, 12).hashCode, p.hashCode);
  // `identical(a, b)` still evaluates a before b.
  order = 0;
  Expect.isFalse(identical(tagged(0), tagged(1)));
  order = 0;
  final Object first = tagged(0);
  Expect.isFalse(identical(first, tagged(1))); // only b is a value type

  // Escapes into a list, a map key, a set and a closure.
  sink.clear();
  escape(sum(2));
  Expect.equals(const P3(2, 4, 6), sink.single);
  final map = <P3, String>{sum(3): 'three'};
  Expect.equals('three', map[const P3(3, 6, 9)]);
  Expect.isTrue({sum(1), const P3(1, 2, 3)}.length == 1);
  final captured = sum(5);
  P3 closure() => captured;
  Expect.equals(const P3(5, 10, 15), closure());

  // Escapes into another isolate (copied) and back.
  final port = ReceivePort();
  await Isolate.spawn((SendPort send) => send.send(sum(6)), port.sendPort);
  Expect.equals(const P3(6, 12, 18), await port.first);
  Expect.equals(const P3(7, 14, 21), await Isolate.run(() => sum(7)));
  Expect.equals(mixed(3), await Isolate.run(() => mixed(3)));

  // Escapes through FFI as a handle and comes back equal.
  final back = passObjectToC(sum(8));
  Expect.equals(const P3(8, 16, 24), back);
}
