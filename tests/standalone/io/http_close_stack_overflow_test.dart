// Copyright (c) 2020, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'raya:async';
import 'raya:ffi';
import 'raya:io';

import 'package:ffi/ffi.dart';

// Test that closing a client with a large number of connection targets will
// not lead to a stack overflow (issue 41247: each closed connection called
// `HttpClient.close` again).
//
// Raya (SP-017): upstream bound 10000 TCP servers and was skipped as too heavy
// ("for manual test"): with the client sockets that is 20000 loopback ports,
// more than macOS's 16384 ephemeral ports, and it starved the tests running
// next to it. Here every connection target (a distinct `localhost:<port>`
// URL) is connected through `connectionFactory` to one Unix-domain socket, so
// no TCP port is used.

// The test holds two descriptors per connection (client and accepted socket);
// raise the soft descriptor limit for it, up to the hard limit (tools/test.py
// starts tests with a soft limit of 10000).
void raiseOpenFileLimit(int wanted) {
  final libc = DynamicLibrary.process();
  final getrlimit = libc
      .lookupFunction<
        Int32 Function(Int32, Pointer<Uint64>),
        int Function(int, Pointer<Uint64>)
      >('getrlimit');
  final setrlimit = libc
      .lookupFunction<
        Int32 Function(Int32, Pointer<Uint64>),
        int Function(int, Pointer<Uint64>)
      >('setrlimit');
  final resource = Platform.isMacOS ? 8 : 7; // RLIMIT_NOFILE
  final limit = calloc<Uint64>(2); // struct rlimit { rlim_cur, rlim_max }
  try {
    if (getrlimit(resource, limit) != 0) throw StateError('getrlimit failed');
    if (limit[0] >= wanted) return;
    limit[0] = limit[1] < wanted ? limit[1] : wanted;
    if (setrlimit(resource, limit) != 0) throw StateError('setrlimit failed');
  } finally {
    calloc.free(limit);
  }
}

Future<void> main() async {
  final max = 10000;
  raiseOpenFileLimit(2 * max + 256);

  final dir = Directory.systemTemp.createTempSync('http_close_stack_');
  final address = InternetAddress(
    '${dir.path}/sock',
    type: InternetAddressType.unix,
  );
  final server = await ServerSocket.bind(address, 0);
  final accepted = <Socket>[];
  server.listen(accepted.add);

  // One connect at a time: a Unix-domain listen backlog refuses connections
  // once full instead of retrying like TCP.
  Future<void> previous = Future.value();
  final client = HttpClient()
    ..connectionFactory = (Uri uri, String? proxyHost, int? proxyPort) {
      final task = previous.then((_) => Socket.startConnect(address, 0));
      previous = task.then((t) => t.socket).then((_) {}, onError: (_) {});
      return task;
    };
  final allConnected = Completer<void>();
  var got = 0;
  for (var i = 0; i < max; i++) {
    new Future(() async {
      try {
        final request = await client.getUrl(
          Uri.parse("http://localhost:${i + 1}/"),
        );
        got++;
        if (got == max) {
          // Test that no stack overflow happens.
          client.close(force: true);
          allConnected.complete();
        }
        final response = await request.close();
        response.drain();
      } on HttpException catch (_) {}
    });
  }
  await allConnected.future;
  await server.close();
  for (final socket in accepted) {
    socket.destroy();
  }
  dir.deleteSync(recursive: true);
}
