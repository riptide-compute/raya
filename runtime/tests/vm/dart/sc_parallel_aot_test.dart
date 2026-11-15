// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Splart (SP-015, #2033): gen_snapshot's parallel AOT compilation writes the
// same snapshot, byte for byte, for every number of workers, including the
// sequential compiler (--parallel-aot-workers=1); with
// --parallel-aot-debug=4 it also compiles every function it took from a
// worker again and checks the flow graph. The snapshot runs.

import "dart:io";

import 'package:expect/config.dart';
import 'package:expect/expect.dart';
import 'package:path/path.dart' as path;

import 'use_flag_test_helper.dart';

main(List<String> args) async {
  if (!isVmAotConfiguration) {
    return; // Running in JIT: AOT binaries not available.
  }

  if (Platform.isAndroid) {
    return; // SDK tree and gen_snapshot not available on the test device.
  }

  await withTempDir('sc_parallel_aot', (String tempDir) async {
    // A program with many functions, closures and constants.
    final script = path.join(sdkDir, 'pkg/kernel/bin/dump.dart');
    final scriptDill = path.join(tempDir, 'kernel_dump.dill');
    await run('pkg/vm/tool/gen_kernel', <String>[
      '--aot',
      '--platform=$platformDill',
      '-o',
      scriptDill,
      script,
    ]);

    Future<List<int>> compile(List<String> flags) async {
      // Always the same path: the Mach-O output records it. Each result is
      // read before the next compilation overwrites it.
      final snapshot = path.join(tempDir, 'aot.snapshot');
      await run(genSnapshot, <String>[
        '--deterministic',
        ...flags,
        if (Platform.isMacOS) ...[
          '--snapshot-kind=app-aot-macho-dylib',
          '--macho=$snapshot',
          // The install name defaults to the output path.
          '--macho-install-name=@rpath/aot.dylib',
        ] else ...[
          '--snapshot-kind=app-aot-elf',
          '--elf=$snapshot',
        ],
        scriptDill,
      ]);
      return File(snapshot).readAsBytesSync();
    }

    final sequential = await compile(<String>[
      '--parallel-aot-workers=1',
    ]);
    for (final workers in <int>[2, 4, 8]) {
      final parallel = await compile(<String>[
        '--parallel-aot-workers=$workers',
      ]);
      Expect.listEquals(sequential, parallel, '$workers workers');
    }
    final verified = await compile(<String>[
      '--parallel-aot-workers=4',
      '--parallel-aot-debug=4',
    ]);
    Expect.listEquals(sequential, verified, 'verified');

    // The snapshot (the last one written) runs.
    await run(dartPrecompiledRuntime, <String>[
      path.join(tempDir, 'aot.snapshot'),
      scriptDill,
      path.join(tempDir, 'ignored.txt'),
    ]);
  });
}
