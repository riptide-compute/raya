// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

/// Splart (SP-009, Splorbird): iOS code push prototype.
///
/// A patch is a dynamic module (bytecode, built by dart2bytecode against the
/// release's kernel) whose entry point returns `[name, release, replacement,
/// ...]` triples of static function tear-offs. [applyPatch] loads it and makes
/// each release function run its replacement in the interpreter. Release call
/// sites reach the replacement when the release was compiled with
/// `--splorbird-patchable-calls`. See docs/engine/splorbird-ios.md in the
/// SplitClub monorepo.
library;

import 'dart:typed_data' show Uint8List;
import 'dart:_internal' as internal;

/// Loads the patch in [bytes] and applies it. Returns the number of functions
/// replaced.
Future<int> applyPatch(Uint8List bytes) async {
  final triples = await internal.loadDynamicModule(bytes: bytes) as List;
  final pairs = <Object?>[];
  for (var i = 0; i + 2 < triples.length; i += 3) {
    pairs
      ..add(triples[i + 1])
      ..add(triples[i + 2]);
  }
  return internal.splorbirdRedirect(pairs);
}
