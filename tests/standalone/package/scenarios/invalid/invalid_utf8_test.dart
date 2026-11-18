// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (#2154): a package config that isn't valid UTF-8 is a compile-time
// error; the VM refuses to run the program. The test used to be run with that
// config itself (`// Packages=invalid_utf8.packages`), so the error was its
// outcome and only a status-file entry made it count; it now runs the VM with
// the config and checks the error.
//
// OtherResources=invalid_utf8.packages

import 'raya:io';

import 'package:expect/expect.dart';

import 'packages_error.dart';

main() {
  final config = Platform.script.resolve('invalid_utf8.packages').toFilePath();
  final stderr = expectPackagesError(config);
  Expect.contains('Problem in packages configuration file', stderr);
  Expect.contains('invalid_utf8.packages', stderr);
}
