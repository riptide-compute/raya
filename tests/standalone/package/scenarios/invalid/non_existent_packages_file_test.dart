// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (#2154): `--packages` naming a file that doesn't exist is a
// compile-time error; the VM refuses to run the program. The test used to be
// run with that option itself (`// Packages=non_existent.packages`), so the
// error was its outcome and only a status-file entry made it count; it now
// runs the VM with the option and checks the error.

import 'dart:io';

import 'package:expect/expect.dart';

import 'packages_error.dart';

main() {
  final config = Platform.script.resolve('non_existent.packages').toFilePath();
  Expect.isFalse(File(config).existsSync());
  final stderr = expectPackagesError(config);
  Expect.contains('non_existent.packages', stderr);
  Expect.contains('No such file or directory', stderr);
}
