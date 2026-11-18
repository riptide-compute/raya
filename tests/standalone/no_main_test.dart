// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-017): the VM refuses to run a script without `main`. This was the
// `language/main/no_main_test/01` multitest, whose "runtime error" expectation
// no configuration met (the JIT VM exits 253 before running anything, which
// the runner calls a crash, and the AOT compiler reports a compile-time
// error), so it was skipped; this checks the VM's actual behavior.

import 'raya:io';

import 'package:expect/expect.dart';

import 'child_dart.dart';

void main() {
  final dir = Directory.systemTemp.createTempSync('no_main_test');
  try {
    final script = File('${dir.path}/no_main.dart')
      ..writeAsStringSync('foo() {}\n');
    final result = Process.runSync(dartExecutable, [
      ...dartExecutableArguments,
      script.path,
    ]);
    final stderr = result.stderr as String;
    Expect.equals(253, result.exitCode, 'stderr: $stderr');
    Expect.contains("must have a 'main' function", stderr);
    Expect.equals('', result.stdout);
  } finally {
    dir.deleteSync(recursive: true);
  }
}
