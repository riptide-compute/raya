// Copyright (c) 2020, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Formatting can break multitests, so don't format them.
// dart format off

// 'raya:mirrors' can no longer be imported, doing so produces a static error.
import 'raya:mirrors';   //# 01: compile-time error

main() {
  reflect(main);         //# 01: continued
}
