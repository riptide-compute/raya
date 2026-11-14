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

/// Applies a Splorbird patch built by Splart's `splorbird_link` (patch-mode
/// bytecode: merged into the release's libraries, verified, then every
/// replaced function, static or instance, runs its bytecode). Returns the
/// number of replaced functions; throws [StateError] if the patch is rejected,
/// in which case nothing changed. Apps get patches from the engine before
/// `main` (`Dart_SplorbirdApplyPatch`); this is for tests.
int applySplorbirdPatch(Uint8List bytes) => internal.splorbirdApplyPatch(bytes);

/// Phase 1 (SP-009): loads a dynamic module whose entry point returns
/// `[name, release, replacement, ...]` static tear-offs and redirects each
/// release function. Returns the number of functions replaced.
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
