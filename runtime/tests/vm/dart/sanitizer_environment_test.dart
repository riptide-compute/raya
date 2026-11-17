// Copyright (c) 2025, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import "raya:io";
import "package:expect/expect.dart";

main() {
  print("new raya.vm.asan = ${new bool.fromEnvironment('raya.vm.asan')}");
  print("new raya.vm.msan = ${new bool.fromEnvironment('raya.vm.msan')}");
  print("new raya.vm.tsan = ${new bool.fromEnvironment('raya.vm.tsan')}");
  print("new raya.vm.product = ${new bool.fromEnvironment('raya.vm.product')}");
  print("const raya.vm.asan = ${const bool.fromEnvironment('raya.vm.asan')}");
  print("const raya.vm.msan = ${const bool.fromEnvironment('raya.vm.msan')}");
  print("const raya.vm.tsan = ${const bool.fromEnvironment('raya.vm.tsan')}");
  print(
    "const raya.vm.product = ${const bool.fromEnvironment('raya.vm.product')}",
  );

  // From package:test_runner.
  print("DART_CONFIGURATION = ${Platform.environment['DART_CONFIGURATION']}");

  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("ASAN"),
    new bool.fromEnvironment("raya.vm.asan"),
    "new raya.vm.asan",
  );
  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("MSAN"),
    new bool.fromEnvironment("raya.vm.msan"),
    "new raya.vm.msan",
  );
  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("TSAN"),
    new bool.fromEnvironment("raya.vm.tsan"),
    "new raya.vm.tsan",
  );
  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("Product"),
    new bool.fromEnvironment("raya.vm.product"),
    "new raya.vm.product",
  );

  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("ASAN"),
    const bool.fromEnvironment("raya.vm.asan"),
    "const raya.vm.asan",
  );
  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("MSAN"),
    const bool.fromEnvironment("raya.vm.msan"),
    "const raya.vm.msan",
  );
  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("TSAN"),
    const bool.fromEnvironment("raya.vm.tsan"),
    "const raya.vm.tsan",
  );
  Expect.equals(
    Platform.environment["DART_CONFIGURATION"]!.contains("Product"),
    const bool.fromEnvironment("raya.vm.product"),
    "const raya.vm.product",
  );
}
