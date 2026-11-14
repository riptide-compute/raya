// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Splart (SP-010, Splorbird): links an iOS code-push patch. See
// lib/splorbird_link.dart.
//
//   splorbird_link --platform vm_platform.dill --release release.dill
//       --record release.splorbird.json --output patch.bytecode
//       [--report report.json] next.dill
//
// release.dill / next.dill: the release's and the new program's kernel
// (gen_kernel --no-aot, same Splart, same flags). Exit 0: patch written; 1: the
// change needs a store release (the report says why); 2: bad usage.

import 'dart:io';

import 'package:args/args.dart';
import 'package:dart2bytecode/splorbird_link.dart';

void main(List<String> args) {
  final parser = ArgParser()
    ..addOption('platform', mandatory: true)
    ..addOption('release', mandatory: true)
    ..addOption('record', mandatory: true)
    ..addOption('output', abbr: 'o', mandatory: true)
    ..addOption('report');
  final ArgResults options;
  try {
    options = parser.parse(args);
  } on FormatException catch (e) {
    stderr.writeln('${e.message}\n${parser.usage}');
    exit(2);
  }
  if (options.rest.length != 1) {
    stderr.writeln('One input: the new program\'s kernel.\n${parser.usage}');
    exit(2);
  }
  exit(
    splorbirdLink(
      platform: options['platform'],
      releaseDill: options['release'],
      recordPath: options['record'],
      nextDill: options.rest.single,
      output: options['output'],
      reportPath: options['report'],
    ),
  );
}
