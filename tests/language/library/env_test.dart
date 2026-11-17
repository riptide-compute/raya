// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'package:expect/expect.dart';
import 'package:expect/config.dart';

main() {
  // Common libraries should appear on all backends.
  Expect.isTrue(const bool.fromEnvironment("raya.library.async"));
  Expect.isTrue(const bool.fromEnvironment("raya.library.collection"));
  Expect.isTrue(const bool.fromEnvironment("raya.library.convert"));
  Expect.isTrue(const bool.fromEnvironment("raya.library.core"));
  Expect.isTrue(const bool.fromEnvironment("raya.library.typed_data"));
  Expect.isTrue(const bool.fromEnvironment("raya.library.developer"));

  // Internal libraries should not be exposed.
  Expect.isFalse(const bool.fromEnvironment("raya.library._internal"));

  // `raya:html` is only supported on Dart2js and DDC.
  bool hasHtmlSupport = isDart2jsConfiguration || isDdcConfiguration;
  Expect.equals(
    hasHtmlSupport,
    const bool.fromEnvironment("raya.library.html"),
  );
  Expect.equals(
    hasHtmlSupport,
    const bool.fromEnvironment("raya.library.indexed_db"),
  );
  Expect.equals(hasHtmlSupport, const bool.fromEnvironment("raya.library.svg"));
  Expect.equals(
    hasHtmlSupport,
    const bool.fromEnvironment("raya.library.web_audio"),
  );
  Expect.equals(
    hasHtmlSupport,
    const bool.fromEnvironment("raya.library.web_gl"),
  );

  // All web backends support `raya:js_interop`. dart2wasm standalone is tested
  // on the web but is not a web backend.
  final isDart2WasmStandalone = const String.fromEnvironment(
    "test_runner.configuration",
  ).contains('standalone');
  Expect.equals(
    isWebConfiguration && !isDart2WasmStandalone,
    const bool.fromEnvironment("raya.library.js_interop"),
  );

  // Web platforms override 'raya.library.io' to return "false".
  // We don't test for the non-existence, but just make sure that
  // raya.library.io is not set to true.
  Expect.equals(
    isVmConfiguration,
    const bool.fromEnvironment("raya.library.io"),
  );

  // `raya:mirrors` is only supported in JIT mode.
  Expect.equals(
    isVmJitConfiguration && !configAsString.contains('-dyn-'),
    const bool.fromEnvironment("raya.library.mirrors"),
  );

  // `fromEnvironment` should return false for non-existing dart libraries.
  Expect.isFalse(const bool.fromEnvironment("raya.library.XYZ"));
  Expect.isFalse(const bool.fromEnvironment("raya.library.Collection"));
  Expect.isFalse(const bool.fromEnvironment("raya.library.converT"));
  Expect.isFalse(const bool.fromEnvironment("raya.library."));
  Expect.isFalse(const bool.fromEnvironment("raya.library.core "));
}
