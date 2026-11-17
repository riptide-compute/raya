// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (#2154): shared by the invalid package-config scenarios.

import 'dart:io';

import 'package:expect/expect.dart';

import '../../../child_dart.dart';

/// Runs a program that prints a marker with `--packages=[config]` and checks
/// that the VM rejects it with a compile-time error (exit code 254) before the
/// program runs. Returns the VM's stderr.
String expectPackagesError(String config) {
  final dir = Directory.systemTemp.createTempSync('raya_packages_error');
  try {
    final script = File('${dir.path}/main.dart')
      ..writeAsStringSync("main() { print('ran'); }\n");
    final result = Process.runSync(dartExecutable, [
      '--packages=$config',
      script.path,
    ]);
    final stderr = result.stderr as String;
    Expect.equals(254, result.exitCode, 'exit code; stderr: $stderr');
    Expect.isFalse((result.stdout as String).contains('ran'), 'program ran');
    return stderr;
  } finally {
    dir.deleteSync(recursive: true);
  }
}
