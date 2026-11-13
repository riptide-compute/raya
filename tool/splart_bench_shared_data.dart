// Splart (SP-003, #1100): shared statics across isolates vs. message passing.
//
//   dart --experimental-shared-data tool/splart_bench_shared_data.dart
//
// 1. Read: N isolates each read a 1 MiB table. Shared: the table is a
//    `vm:shared` static, read in place. Copy: the table is sent to each
//    isolate (Isolate.run copies its captured state).
// 2. Count: N isolates bump one counter K times. Shared: a `vm:shared`
//    Int64List under a shared Mutex. Ports: each isolate sends its count back.

import 'dart:concurrent';
import 'dart:isolate';
import 'dart:typed_data';

const isolates = 8;
const tableBytes = 1 << 20;
const reads = 20;
const bumps = 100000;

@pragma('vm:shared')
final Uint8List sharedTable = Uint8List(tableBytes)..fillRange(0, tableBytes, 1);

@pragma('vm:shared')
final Int64List counter = Int64List(1);

@pragma('vm:shared')
final Mutex lock = Mutex();

int sum(Uint8List t) {
  var s = 0;
  for (var r = 0; r < reads; r++) {
    for (var i = 0; i < t.length; i += 64) {
      s += t[i];
    }
  }
  return s;
}

Future<int> time(Future<void> Function() body) async {
  final sw = Stopwatch()..start();
  await body();
  return sw.elapsedMicroseconds;
}

Future<void> main() async {
  final local = Uint8List(tableBytes)..fillRange(0, tableBytes, 1);
  for (var warm = 0; warm < 2; warm++) {
    final shared = await time(() => Future.wait([
          for (var i = 0; i < isolates; i++) Isolate.run(() => sum(sharedTable)),
        ]));
    final copied = await time(() => Future.wait([
          for (var i = 0; i < isolates; i++) Isolate.run(() => sum(local)),
        ]));
    counter[0] = 0;
    final locked = await time(() => Future.wait([
          for (var i = 0; i < isolates; i++)
            Isolate.run(() {
              for (var k = 0; k < bumps; k++) {
                lock.runLocked(() => counter[0]++);
              }
            }),
        ]));
    if (counter[0] != isolates * bumps) throw 'lost updates: ${counter[0]}';
    var total = 0;
    final ports = await time(() async {
      final counts = await Future.wait([
        for (var i = 0; i < isolates; i++)
          Isolate.run(() {
            var c = 0;
            for (var k = 0; k < bumps; k++) {
              c++;
            }
            return c;
          }),
      ]);
      total = counts.fold(0, (a, b) => a + b);
    });
    if (total != isolates * bumps) throw 'bad total';
    if (warm == 1) {
      print('isolates=$isolates table=${tableBytes >> 10} KiB');
      print('read 1 MiB table, shared static:      ${shared ~/ 1000} ms');
      print('read 1 MiB table, copied per isolate: ${copied ~/ 1000} ms');
      print('${isolates * bumps} bumps, shared counter + Mutex: ${locked ~/ 1000} ms');
      print('${isolates * bumps} bumps, local + result via port: ${ports ~/ 1000} ms');
    }
  }
}
