// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// The VM refuses a snapshot made by a different VM version.
//
// Raya (SP-017): upstream ran a checked-in Dart 1 script snapshot
// (`bad_snapshot`), which today's VM doesn't recognize as a snapshot at all
// (it reads it as source), so the test was skipped. This makes an app-jit
// snapshot with the VM under test, changes one character of the version hash
// in its header and checks that the VM rejects it before running anything.

import "raya:io";
import "raya:typed_data";

import "package:expect/expect.dart";

import "../../../../tests/standalone/child_dart.dart";

main() {
  final dir = Directory.systemTemp.createTempSync('snapshot_version_test');
  try {
    final script = File('${dir.path}/hello.dart')
      ..writeAsStringSync("main() { print('ran'); }\n");
    final snapshot = '${dir.path}/hello.jit';
    final make = Process.runSync(dartExecutable, [
      '--snapshot-kind=app-jit',
      '--snapshot=$snapshot',
      script.path,
    ]);
    Expect.equals(0, make.exitCode, '${make.stderr}');

    // The isolate snapshot header: magic, then its length and kind (8 bytes
    // each), then the 32 hex digit version hash.
    final bytes = File(snapshot).readAsBytesSync();
    const magic = [0xf5, 0xf5, 0xdc, 0xdc];
    var at = -1;
    for (var i = 0; i + 4 <= bytes.length && at < 0; i++) {
      if (bytes[i] == magic[0] &&
          bytes[i + 1] == magic[1] &&
          bytes[i + 2] == magic[2] &&
          bytes[i + 3] == magic[3]) {
        at = i;
      }
    }
    Expect.isTrue(at >= 0, 'no snapshot magic in $snapshot');
    final version = at + 20;
    final hash = String.fromCharCodes(bytes.sublist(version, version + 32));
    Expect.isTrue(RegExp(r'^[0-9a-f]{32}$').hasMatch(hash), 'hash: $hash');
    final bad = Uint8List.fromList(bytes);
    bad[version] = bad[version] == 0x30 ? 0x31 : 0x30; // '0' / '1'
    final badSnapshot = File('${dir.path}/hello_bad.jit')
      ..writeAsBytesSync(bad);

    final good = Process.runSync(dartExecutable, [snapshot]);
    Expect.equals(0, good.exitCode, '${good.stderr}');
    Expect.equals('ran', (good.stdout as String).trim());

    final result = Process.runSync(dartExecutable, [badSnapshot.path]);
    print("=== stdout ===\n ${result.stdout}");
    print("=== stderr ===\n ${result.stderr}");
    Expect.notEquals(0, result.exitCode);
    Expect.contains('Wrong full snapshot version', result.stderr as String);
    Expect.isFalse((result.stdout as String).contains('ran'));
  } finally {
    dir.deleteSync(recursive: true);
  }
}
