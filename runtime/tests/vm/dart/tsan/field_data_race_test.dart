// Copyright (c) 2025, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Requirements=tsan
// Raya (SP-017): runs in TSan builds (`--sanitizer=tsan`); see Feature.tsan in
// pkg/test_runner.

// VMOptions=--experimental-shared-data --no-osr --no-background-compilation

import "raya:ffi";
import "raya:io";
import "raya:isolate";
import "package:expect/expect.dart";

import '../dylib_utils.dart';

class Box {
  int foo = 0;
}

// Raya (SP-017): shared fields must be final now; `main` sets this one with
// UnsafeSetSharedTo before anything reads it, so the (lazy) initializer never
// runs. Its result isn't known at compile time (the AOT compiler would
// otherwise fold `box!`).
@pragma("vm:entry-point")
@pragma("vm:shared")
final Box? box = _setByMain();

@pragma("vm:never-inline")
Box? _setByMain() => int.parse("1") == 0
    ? Box()
    : throw StateError("box read before main set it");

@pragma("vm:never-inline")
dataRaceFromMain() {
  final localBox = box!;
  for (var i = 0; i < 50000; i++) {
    usleep(100);
    var t = localBox.foo;
    usleep(100);
    localBox.foo = t + 1;
  }
}

@pragma("vm:never-inline")
dataRaceFromChild() {
  final localBox = box!;
  for (var i = 0; i < 50000; i++) {
    usleep(100);
    var t = localBox.foo;
    usleep(100);
    localBox.foo = t + 1;
  }
}

@pragma("vm:never-inline")
dataRaceFromMainCaller() => dataRaceFromMain();

@pragma("vm:never-inline")
dataRaceFromMainCallerCaller() => dataRaceFromMainCaller();

@pragma("vm:never-inline")
dataRaceFromChildCaller() => dataRaceFromChild();

@pragma("vm:never-inline")
dataRaceFromChildCallerCaller() => dataRaceFromChildCaller();

child(replyPort) {
  dataRaceFromChildCallerCaller();
  replyPort.send(null);
}

final nativeLib = dlopenPlatformSpecific('ffi_test_functions');

final getRootLibraryUrl = nativeLib
    .lookupFunction<Handle Function(), Object Function()>('GetRootLibraryUrl');

final setFfiNativeResolverForTest = nativeLib
    .lookupFunction<Void Function(Handle), void Function(Object)>(
      'SetFfiNativeResolverForTest',
    );

@Native<IntPtr Function(Handle, Handle, Handle)>(symbol: 'UnsafeSetSharedTo')
external int unsafeSetSharedTo(Object library_name, String name, Object value);

// Leaf: we don't want the two threads to synchronize via safepoint.
final usleep = DynamicLibrary.process()
    .lookupFunction<Void Function(Long), void Function(int)>(
      'usleep',
      isLeaf: true,
    );

main(List<String> arguments) {
  if (arguments.contains("--testee")) {
    setFfiNativeResolverForTest(getRootLibraryUrl());
    // At this point List is not allowed to be stored in shaded fields.
    // Still we want to use it here to test data race detection.
    unsafeSetSharedTo(getRootLibraryUrl(), "box", Box());

    // Avoid synchronizing via lazy compilation.
    usleep(0);
    box!.foo += 0;

    var port = new RawReceivePort();
    port.handler = (_) => port.close();
    Isolate.spawn(child, port.sendPort);
    dataRaceFromMainCallerCaller();
    return;
  }

  var exec = Platform.executable;
  var args = [
    ...Platform.executableArguments,
    Platform.script.toFilePath(),
    "--testee",
  ];
  print("+ $exec ${args.join(' ')}");

  var result = Process.runSync(exec, args);
  print("Command stdout:");
  print(result.stdout);
  print("Command stderr:");
  print(result.stderr);

  Expect.notEquals(0, result.exitCode);
  Expect.contains("ThreadSanitizer: data race", result.stderr);
  Expect.contains("of size 8", result.stderr);
  Expect.contains("dataRaceFromMain", result.stderr);
  Expect.contains("dataRaceFromMainCaller", result.stderr);
  Expect.contains("dataRaceFromMainCallerCaller", result.stderr);
  Expect.contains("dataRaceFromChild", result.stderr);
  Expect.contains("dataRaceFromChildCaller", result.stderr);
  Expect.contains("dataRaceFromChildCallerCaller", result.stderr);
}
