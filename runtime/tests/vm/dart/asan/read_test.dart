// Copyright (c) 2025, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Requirements=asan
// Raya (SP-017): runs in ASan builds (`--sanitizer=asan`); see Feature.asan in
// pkg/test_runner. Was a multitest with one section per element type, whose
// "none" section had no `p` and couldn't compile; the parent now runs the
// testee once per type.

import "dart:ffi";
import "dart:io";
import "package:expect/expect.dart";

@Native<Pointer Function(IntPtr)>(symbol: 'malloc')
external Pointer malloc(int size);
@Native<Void Function(Pointer)>(symbol: 'free')
external void free(Pointer ptr);

// Element type, allocation size and access size of each case.
const cases = <String, int>{
  "int8": 1,
  "uint8": 1,
  "int16": 2,
  "uint16": 2,
  "int32": 4,
  "uint32": 4,
  "int64": 8,
  "uint64": 8,
  "float32": 4,
  "float64": 8,
};

@pragma("vm:never-inline")
expectedFunction(String type) {
  switch (type) {
    case "int8":
      var p = malloc(1).cast<Int8>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "uint8":
      var p = malloc(1).cast<Uint8>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "int16":
      var p = malloc(2).cast<Int16>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "uint16":
      var p = malloc(2).cast<Uint16>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "int32":
      var p = malloc(4).cast<Int32>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "uint32":
      var p = malloc(4).cast<Uint32>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "int64":
      var p = malloc(8).cast<Int64>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "uint64":
      var p = malloc(8).cast<Uint64>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "float32":
      var p = malloc(4).cast<Float>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
    case "float64":
      var p = malloc(8).cast<Double>();
      free(p);
      print(p[0]);  // ASAN: heap-use-after-free
  }
}

main(List<String> arguments) {
  if (arguments.length == 2 && arguments[0] == "--testee") {
    expectedFunction(arguments[1]);
    return;
  }

  for (final MapEntry(key: type, value: size) in cases.entries) {
    var exec = Platform.executable;
    var args = [
      ...Platform.executableArguments,
      Platform.script.toFilePath(),
      "--testee",
      type,
    ];
    print("+ $exec ${args.join(' ')}");

    var result = Process.runSync(exec, args);
    print("Command stdout:");
    print(result.stdout);
    print("Command stderr:");
    print(result.stderr);

    Expect.notEquals(0, result.exitCode, type);
    Expect.contains("AddressSanitizer: heap-use-after-free", result.stderr);
    Expect.contains("READ of size $size", result.stderr);
    if (Platform.executable.contains("aotruntime") && !Platform.isWindows) {
      Expect.contains("expectedFunction", result.stderr);
    }
  }
}
