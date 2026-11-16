// Copyright (c) 2019, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'dart:async';
import 'dart:io';
import 'dart:isolate';

import 'package:expect/expect.dart';
import 'package:http/http.dart' as http;

// Raya (SP-016, #2154): the client keeps 16 requests in flight, and each
// request is a new loopback connection that stays in TIME_WAIT for 2*MSL
// (30 s on macOS). Unpaced, the client opened ~540 connections a second, filled
// the whole 16,384-port ephemeral range, and socket tests running beside it
// failed to connect with EAGAIN (errno 35). Each in-flight slot now waits
// [requestPause] between requests: ~107 connections a second, a fifth of the
// range.
const requestPause = Duration(milliseconds: 150);
const clientSeconds = 20;
// At most 16 / 0.15 s connections a second, plus slack for timing; at least
// enough served requests to keep the workers busy while they are killed and
// respawned (what the test is for).
const maxConnectionsPerSecond = 120;
const minConnections = 200;

void main() async {
  // Start a server to obtain a randomly assigned, free port.
  final mainServer = await HttpServer.bind('::1', 0, shared: true);
  final sharedPort = mainServer.port;

  final workers = List<ServerWorker>.generate(
    4,
    (i) => ServerWorker(i, sharedPort),
  );
  await Future.wait(workers.map((w) => w.start()));
  mainServer.close();

  await Future.delayed(Duration(seconds: 1));
  // spawn client isolate
  final counts = ReceivePort();
  var connections = 0, served = 0;
  counts.listen((n) {
    connections = (n as List)[0] as int;
    served = n[1] as int;
  });
  final clientisolate = await Isolate.spawn(client, [
    sharedPort,
    counts.sendPort,
  ]);
  // Wait for 20 secs. It used to crash within 10 seconds.
  await Future.delayed(Duration(seconds: clientSeconds));

  workers.forEach((w) {
    w.respawn = false;
    w.terminate();
  });
  print('kill client isolates');
  clientisolate.kill();
  counts.close();
  print(
    'client connections: $connections ($served served) in $clientSeconds s',
  );
  Expect.isTrue(
    served >= minConnections,
    'client kept the workers busy: $served served',
  );
  Expect.isTrue(
    connections <= maxConnectionsPerSecond * clientSeconds,
    'client stayed inside the ephemeral port budget: $connections connections',
  );
}

class ServerWorker {
  final int workerid;
  final int port;
  Isolate? _isolate;
  bool respawn = true;

  ServerWorker(this.workerid, this.port);

  Future<void> start() async {
    final onExit = ReceivePort();
    onExit.listen((_) {
      onExit.close();
      // Respawn another isolate
      if (respawn) start();
    });
    final ready = ReceivePort();
    _isolate = await Isolate.spawn(
      _main,
      [workerid, port, ready.sendPort],
      errorsAreFatal: true,
      onExit: onExit.sendPort,
    );
    await ready.first;
    if (workerid == 0) terminate();
  }

  void terminate() {
    Future.delayed(Duration(seconds: 1), () {
      print('terminate ${workerid}');
      _isolate?.kill();
      _isolate = null;
    });
  }

  static _main(List args) async {
    final workerid = args[0] as int;
    final port = args[1] as int;
    final readyPort = args[2] as SendPort;

    final server = await HttpServer.bind('::1', port, shared: true);
    readyPort.send(null);
    server.listen((HttpRequest request) {
      print('from worker ${workerid}');
      final response = request.response;
      response.statusCode = HttpStatus.ok;
      response.write('server worker ${workerid}');
      response.close();
    });
  }
}

var _connections = 0, _served = 0;

Future<String> get(Uri url, SendPort counts) async {
  while (true) {
    try {
      _connections++;
      await http.get(url);
      _served++;
      return '';
    } catch (err) {
    } finally {
      counts.send([_connections, _served]);
      await Future.delayed(requestPause);
    }
  }
}

void client(List args) async {
  final port = args[0] as int;
  final counts = args[1] as SendPort;
  while (true) {
    final futures = <Future>[];
    final numAtOnce = 16; // enough to keep the server busy
    for (int i = 0; i < numAtOnce; ++i) {
      futures.add(get(Uri.http('localhost:$port', ''), counts).then((_) {}));
    }
    await Future.wait(futures);
  }
}
