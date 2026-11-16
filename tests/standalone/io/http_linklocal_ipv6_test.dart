// Copyright (c) 2019, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-017): serves HTTP on a link-local IPv6 address with a zone id
// (`fe80::...%<interface>`) and fetches from it. Upstream needed a hand-made
// tap0 interface; this uses the link-local address the host already has,
// preferring the loopback's (macOS always gives lo0 `fe80::1%lo0`).
import 'dart:io';

import 'package:expect/expect.dart';

Future<InternetAddress> linkLocalAddress() async {
  final interfaces = await NetworkInterface.list(
    includeLoopback: true,
    includeLinkLocal: true,
    type: InternetAddressType.IPv6,
  );
  InternetAddress? any;
  for (final interface in interfaces) {
    for (final address in interface.addresses) {
      if (!address.isLinkLocal) continue;
      if (interface.name.startsWith('lo')) return address;
      any ??= address;
    }
  }
  Expect.isNotNull(any, 'the host has no link-local IPv6 address');
  return any!;
}

Future<void> main() async {
  final address = await linkLocalAddress();
  final zone = address.address.indexOf('%');
  Expect.isTrue(zone > 0, 'link-local address without a zone id: $address');
  // The address parses back to itself, zone id included.
  Expect.equals(address.address, InternetAddress(address.address).address);

  final server = await HttpServer.bind(address.address, 0);
  server.listen((request) {
    request.response.write('link-local');
    request.response.close();
  });
  try {
    // RFC 6874: the zone id's `%` is written `%25` in a URI.
    final host =
        '${address.address.substring(0, zone)}%25${address.address.substring(zone + 1)}';
    final client = HttpClient();
    try {
      final request = await client.getUrl(
        Uri.parse('http://[$host]:${server.port}/'),
      );
      final response = await request.close();
      Expect.equals(HttpStatus.ok, response.statusCode);
      final body = await response
          .cast<List<int>>()
          .transform(const SystemEncoding().decoder)
          .join();
      Expect.equals('link-local', body);
    } finally {
      client.close(force: true);
    }
  } finally {
    await server.close();
  }
}
