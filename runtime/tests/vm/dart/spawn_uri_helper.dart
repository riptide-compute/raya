// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-017): `Isolate.spawnUri` in JIT and AOT alike. The AOT runtime only
// spawns AOT snapshots, so in AOT the program is compiled first (gen_kernel
// --aot, gen_snapshot, assembled into a dylib/shared object); upstream skipped
// the spawnUri tests in AOT instead.

import 'dart:io';

import 'package:path/path.dart' as path;

import 'use_flag_test_helper.dart';

/// The URI to give `Isolate.spawnUri` for the Dart program [source] (a path
/// from the SDK root, where the test runner runs every test, or an absolute
/// path): the source itself in JIT, an AOT snapshot of it built in [tempDir]
/// in AOT.
Future<Uri> spawnableUri(String source, String tempDir) async {
  final sourceFile = File(source).absolute;
  if (!sourceFile.existsSync()) throw '$source not found';
  if (!isAOTRuntime) return sourceFile.uri;

  final name = path.basenameWithoutExtension(source);
  final dill = path.join(tempDir, '$name.dill');
  await run(genKernel, <String>[
    '--aot',
    '--platform=$platformDill',
    '--packages=${File('.dart_tool/package_config.json').absolute.path}',
    '-o',
    dill,
    sourceFile.path,
  ]);
  final snapshot = path.join(tempDir, '$name.so');
  await createSnapshot(dill, SnapshotType.assembly, snapshot);
  return File(snapshot).absolute.uri;
}
