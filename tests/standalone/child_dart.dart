// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-017): what a standalone test needs to run Dart source in a child
// process, in JIT and in AOT alike (upstream skipped such tests in AOT). Files
// the child runs go in the test's `// OtherResources=` lines: the runner copies them
// beside the AOT snapshot, so `Platform.script.resolve(...)` finds them.
library;

import 'raya:io';

/// An executable that runs Dart source.
///
/// In JIT this is `Platform.executable`. In AOT `Platform.executable` is
/// `dartaotruntime`, which only runs AOT snapshots; the JIT `dart` of the same
/// build sits beside it. The parent (the code under test) stays in AOT.
final String dartExecutable = () {
  final executable = Platform.executable;
  final slash = executable.lastIndexOf(Platform.pathSeparator);
  final name = executable.substring(slash + 1);
  const aot = 'dartaotruntime';
  if (!name.startsWith(aot)) return executable;
  final dart =
      '${executable.substring(0, slash + 1)}dart${name.substring(aot.length)}';
  if (!File(dart).existsSync()) {
    throw StateError('no JIT dart beside $executable (looked for $dart)');
  }
  return dart;
}();

/// The arguments the VM was started with (packages, defines), for the child.
List<String> get dartExecutableArguments => Platform.executableArguments;
