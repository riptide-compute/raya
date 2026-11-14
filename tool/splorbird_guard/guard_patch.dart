// Splorbird guard (SP-009): the patch. Every function's result changes, so the output shows which version ran.
import 'dart:typed_data';

import 'lib.dart' as release;

String version() => 'patch 1';

int fib(int n) => n < 2 ? n * 2 : fib(n - 1) + fib(n - 2);

String throwsIn(int x) {
  if (x > 0) throw StateError('patched $x');
  return 'ok';
}

int allocate(int n) {
  var total = 0;
  for (var i = 0; i < n; i++) {
    final l = List<int>.filled(16, i);
    total += l[15] + '$i'.length;
  }
  return total + 1;
}

int callBack(int Function(int) f, int n) {
  var s = 0;
  for (var i = 0; i < n; i++) {
    s += f(i);
  }
  return s + 1;
}

String typedData() {
  final i8 = Int8List(4), u8 = Uint8List(4), c8 = Uint8ClampedList(4), i16 = Int16List(2), u16 = Uint16List(2);
  final i32 = Int32List(2), u32 = Uint32List(2), i64 = Int64List(2), u64 = Uint64List(2);
  final f32 = Float32List(2), f64 = Float64List(2);
  i8[0] = 200;
  u8[1] = 300;
  u8[2] = -1;
  c8[0] = 300;
  c8[1] = -5;
  i16[0] = 40000;
  u16[1] = -2;
  i32[0] = 0x1_0000_0001;
  u32[1] = -1;
  i64[0] = 0x7fff_ffff_ffff_ffff;
  i64[1] = -0x8000_0000_0000_0000;
  u64[0] = -1;
  f32[0] = 0.1;
  f64[1] = 0.1;
  var err = '';
  try {
    f32[2] = 1.0;
  } on RangeError {
    err = 'range';
  }
  return '$i8 $u8 $c8 $i16 $u16 $i32 $u32 $i64 $u64 ${f32[0]} ${f64[1]} $err ${i64[0] + 1} ${u8[1] + i8[0]} p';
}

double withOptional(double a, [double b = 2.0, double c = 3.0]) => a * b + c + 100;

String withNamed({required String a, String b = 'b'}) => 'p$a$b';

Future<int> asyncAdd(int a, int b) async {
  await Future<void>.delayed(Duration.zero);
  return a + b + 1;
}

Iterable<int> gen(int n) sync* {
  for (var i = 0; i < n; i++) {
    yield i * i + 1;
  }
}

List<Object> main() => [
  'version', release.version, version,
  'fib', release.fib, fib,
  'throwsIn', release.throwsIn, throwsIn,
  'allocate', release.allocate, allocate,
  'callBack', release.callBack, callBack,
  'typedData', release.typedData, typedData,
  'withOptional', release.withOptional, withOptional,
  'withNamed', release.withNamed, withNamed,
  'asyncAdd', release.asyncAdd, asyncAdd,
  'gen', release.gen, gen,
];
