// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (#2154): a datagram socket's boolean options read back what was set on
// every platform. XNU's getsockopt returns SO_BROADCAST's flag bit (0x20) when
// it is on, and the runtime took only 1 as on, so `broadcastEnabled` read false
// on macOS and iOS after being set to true.

import 'dart:io';

import 'package:expect/async_helper.dart';
import 'package:expect/expect.dart';

Future<void> datagramOptions(InternetAddress address) async {
  final socket = await RawDatagramSocket.bind(address, 0);
  try {
    if (address.type == InternetAddressType.IPv4) {
      Expect.isFalse(socket.broadcastEnabled, 'broadcast default $address');
      socket.broadcastEnabled = true;
      Expect.isTrue(socket.broadcastEnabled, 'broadcast on $address');
      socket.broadcastEnabled = false;
      Expect.isFalse(socket.broadcastEnabled, 'broadcast off $address');
    }
    for (final on in [false, true, false]) {
      socket.multicastLoopback = on;
      Expect.equals(on, socket.multicastLoopback, 'multicastLoopback $address');
    }
  } finally {
    socket.close();
  }
}

void main() async {
  asyncStart();
  for (final address in [
    InternetAddress.loopbackIPv4,
    InternetAddress.anyIPv4,
    InternetAddress.loopbackIPv6,
  ]) {
    await datagramOptions(address);
  }
  asyncEnd();
}
