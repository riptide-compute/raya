// Copyright (c) 2026, SplitClub. Splart (SP-003, #1100).
//
// --experimental-shared-data works on Splart's stable channel (upstream
// FATALs outside dev/main): a `vm:shared` static written by one isolate is
// seen by others, and dart:concurrent loads.
//
// VMOptions=--experimental-shared-data

import 'dart:concurrent';
import 'dart:isolate';
import 'dart:typed_data';

import 'package:expect/expect.dart';

// Shared fields must be final; the shared object itself is mutable.
@pragma('vm:shared')
final Int64List counter = Int64List(1);

@pragma('vm:shared')
final Mutex lock = Mutex();

void bump(int n) {
  for (var i = 0; i < n; i++) {
    lock.runLocked(() => counter[0]++);
  }
}

main() async {
  const isolates = 4, n = 1000;
  await Future.wait([
    for (var i = 0; i < isolates; i++) Isolate.run(() => bump(n)),
  ]);
  Expect.equals(isolates * n, counter[0]);
}
