// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-017): was a legacy multitest with one import per section; its
// "none" section had no import, so `foo` was undefined and it was skipped.
// Every import is now in one program under its own prefix, and the badly
// encoded one is checked by compiling a program that imports it.

import 'raya:io';

// foo() => 42;
import 'data:application/dart;charset=utf-8,foo%28%29%20%3D%3E%2042%3B'
    as percentencoded;
import 'data:text/plain;charset=utf-8,foo%28%29%20%3D%3E%2042%3B' as wrongmime;
import 'data:;charset=utf-8,foo%28%29%20%3D%3E%2042%3B' as nomime;
import 'data:application/dart;charset=utf-16,foo%28%29%20%3D%3E%2042%3B'
    as utf16;
import 'data:application/dart,foo%28%29%20%3D%3E%2042%3B' as nocharset;
import 'data:application/dart;charset=utf-8;base64,Zm9vKCkgPT4gNDI7'
    as base64;

import "package:expect/expect.dart";

import "../../../../tests/standalone/child_dart.dart";

main() {
  Expect.equals(42, percentencoded.foo());
  Expect.equals(42, wrongmime.foo());
  Expect.equals(42, nomime.foo());
  Expect.equals(42, utf16.foo());
  Expect.equals(42, nocharset.foo());
  Expect.equals(42, base64.foo());

  // A data URI whose content doesn't decode to Dart is a compile-time error.
  final dir = Directory.systemTemp.createTempSync('data_uri_import_test');
  try {
    final script = File('${dir.path}/bad_encoded_data.dart')
      ..writeAsStringSync(
        "import 'data:application/dart;charset=utf-8,foo?%9g';\n"
        "main() { print('ran'); }\n",
      );
    final result = Process.runSync(dartExecutable, [
      ...dartExecutableArguments,
      script.path,
    ]);
    Expect.equals(254, result.exitCode, '${result.stderr}');
    Expect.contains('data:application/dart', result.stderr as String);
    Expect.isFalse((result.stdout as String).contains('ran'));
  } finally {
    dir.deleteSync(recursive: true);
  }
}
