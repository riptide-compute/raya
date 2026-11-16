// Copyright (c) 2021, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.
//
// VMOptions=--dwarf-stack-traces --save-debugging-info=$TEST_COMPILATION_DIR/socket_connect_debug.so
//
// Tests stack trace on socket exceptions.
//

import "dart:async";
import "dart:convert";
import "dart:io";

import "package:expect/async_helper.dart";
import "package:expect/config.dart";
import "package:expect/expect.dart";
import "package:native_stack_traces/native_stack_traces.dart";
import "package:path/path.dart" as path;

// Raya (SP-017): runs in JIT too, where stack traces are symbolic already
// (the DWARF flags only take effect in AOT, which decodes with the saved
// debugging information).
Future<List<String>> findFrames(
  Dwarf? dwarf,
  RegExp re,
  StackTrace stackTrace,
) async {
  final lines = await Stream.value(stackTrace.toString())
      .transform(const LineSplitter())
      .toList();
  final frames = Stream.fromIterable(lines);
  return (dwarf == null ? frames : frames.transform(DwarfStackTraceDecoder(dwarf)))
      .where(re.hasMatch)
      .toList();
}

Future<void> main() async {
  asyncStart();
  Dwarf? dwarf;
  if (isVmAotConfiguration) {
    dwarf = Dwarf.fromFile(
      path.join(
        Platform.environment['TEST_COMPILATION_DIR']!,
        'socket_connect_debug.so',
      ),
    )!;
  }
  // Test stacktrace when lookup fails
  try {
    await WebSocket.connect('ws://localhost.tld:0/ws');
  } catch (err, stackTrace) {
    Expect.contains('Failed host lookup', err.toString());
    final decoded = await findFrames(dwarf, RegExp("main"), stackTrace);
    Expect.equals(1, decoded.length);
  }

  // Test stacktrace when connection fails
  try {
    await WebSocket.connect('ws://localhost:0/ws');
  } catch (err, stackTrace) {
    // Port 0: refused on macOS; elsewhere the connection can be made and the
    // upgrade fails. Either way the trace must lead back to main.
    if (err is! SocketException) {
      Expect.contains('was not upgraded to websocket', err.toString());
    }
    final decoded = await findFrames(dwarf, RegExp("main"), stackTrace);
    Expect.equals(1, decoded.length);
  }
  asyncEnd();
}
