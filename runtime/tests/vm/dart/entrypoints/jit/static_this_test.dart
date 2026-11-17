// Copyright (c) 2016, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Requirements=jit
// Raya (SP-017): checks the JIT's choice of entry point as code is optimized
// (optimization counters); entrypoints/aot covers AOT. See Feature.jit in
// pkg/test_runner.
//
// VMOptions=--enable-testing-pragmas --no-background-compilation --optimization-counter-threshold=90
// VMOptions=--enable-testing-pragmas --no-background-compilation --optimization-counter-threshold=90 -Denable_inlining=true
// VMOptions=--enable-testing-pragmas --no-background-compilation --optimization-counter-threshold=-1

import '../static_this.dart';

main(args) => test(args);
