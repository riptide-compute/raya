// Copyright (c) 2018, the Dart project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import "dart:async";
import "dart:convert";
import "dart:io";
import "dart:typed_data";

import "package:expect/expect.dart";

testAsync() async {
  final tmp = await Directory.systemTemp.createTemp(
    "non_utf8_directory_test_async",
  );
  try {
    final rawPath = new Uint8List.fromList([
      ...utf8.encode(tmp.path),
      47, // "/"
      182, // invalid UTF-8
    ]); // Raya (SP-017): inside tmp (it was the working directory)
    final asyncDir = new Directory.fromRawPath(rawPath);
    if (Platform.isMacOS || Platform.isIOS) {
      try {
        await asyncDir.create();
      } on FileSystemException catch (e) {
        // Raya (SP-017): APFS and HFS+ refuse names that aren't UTF-8
        // (EILSEQ); `finally` removes tmp (this deleted it twice).
        Expect.equals(92, e.osError?.errorCode, "$e");
        return;
      }
    } else {
      await asyncDir.create();
    }
    Expect.isTrue(await asyncDir.exists());

    await for (final e in tmp.list()) {
      // FIXME(bkonyi): reenable when rawPath is exposed.
      /*
        if (Platform.isWindows) {
          // Windows replaces invalid characters with � when creating file system
          // entities.
          final raw = e.rawPath;
          Expect.listEquals(raw.sublist(raw.length - 3), [239, 191, 189]);
        } else {
          Expect.equals(e.rawPath.last, 182);
        }
        */
    }
    await asyncDir.delete(recursive: true);
  } finally {
    await tmp.delete(recursive: true);
  }
}

testSync() {
  final tmp = Directory.systemTemp.createTempSync(
    "non_utf8_directory_test_sync",
  );
  try {
    final rawPath = new Uint8List.fromList([
      ...utf8.encode(tmp.path),
      47, // "/"
      182, // invalid UTF-8
    ]); // Raya (SP-017): inside tmp (it was the working directory)
    final syncDir = new Directory.fromRawPath(rawPath);

    if (Platform.isMacOS || Platform.isIOS) {
      try {
        syncDir.createSync();
      } on FileSystemException catch (e) {
        // Raya (SP-017): APFS and HFS+ refuse names that aren't UTF-8
        // (EILSEQ); `finally` removes tmp (this deleted it twice).
        Expect.equals(92, e.osError?.errorCode, "$e");
        return;
      }
    } else {
      syncDir.createSync();
    }
    Expect.isTrue(syncDir.existsSync());

    for (final e in tmp.listSync()) {
      // FIXME(bkonyi): reenable when rawPath is exposed.
      /*
        if (Platform.isWindows) {
          // Windows replaces invalid characters with � when creating file system
          // entities.
          final raw = e.rawPath;
          Expect.listEquals(raw.sublist(raw.length - 3), [239, 191, 189]);
        } else {
          Expect.isTrue(e.rawPath.last, 182);
        }
        */
    }
    syncDir.deleteSync(recursive: true);
  } finally {
    tmp.deleteSync(recursive: true);
  }
}

main() async {
  await testAsync();
  testSync();
}
