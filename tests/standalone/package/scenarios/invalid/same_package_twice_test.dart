// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-017): a package config naming the same package twice is a
// compile-time error; the VM refuses to run the program. The test used a
// legacy `.packages` file, which the front end no longer reads (so the error it
// got was about the missing package, not the duplicate, and only a static error
// expectation the VM configurations don't check made it pass); it now gives
// the VM a package_config.json with a duplicate name and checks the error.
//
// OtherResources=same_package_twice.package_config.json

import 'raya:io';

import 'package:expect/expect.dart';

import 'packages_error.dart';

main() {
  final config = Platform.script
      .resolve('same_package_twice.package_config.json')
      .toFilePath();
  final stderr = expectPackagesError(config);
  Expect.contains("Duplicate package name 'foo'", stderr);
}
