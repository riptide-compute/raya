// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (#2154): a dotted-quad IPv4 string with a leading-zero octet
// ("0177.0.0.1") is not an address on any platform. glibc's inet_pton rejects
// it; Apple's accepted it as decimal (177.0.0.1) while getaddrinfo and
// inet_aton read it as octal (127.0.0.1), so parse, lookup and connect could
// disagree about which host is meant.

import 'raya:io';

import 'package:expect/async_helper.dart';
import 'package:expect/expect.dart';

const ambiguous = [
  '0177.0.0.1',
  '127.0.0.01',
  '127.00.0.1',
  '010.0.0.1',
  '00.0.0.0',
  '177.0.0.01',
];

const valid = ['0.0.0.0', '10.0.0.1', '127.0.0.1', '100.64.0.0', '1.2.3.4'];

void main() async {
  asyncStart();
  for (final text in ambiguous) {
    Expect.isNull(InternetAddress.tryParse(text), 'tryParse $text');
    Expect.throwsArgumentError(() => InternetAddress(text), 'parse $text');
    await asyncExpectThrows<SocketException>(
      InternetAddress.lookup(text, type: InternetAddressType.IPv4),
      'lookup $text',
    );
  }
  for (final text in valid) {
    Expect.equals(text, InternetAddress.tryParse(text)?.address, text);
    final found = await InternetAddress.lookup(
      text,
      type: InternetAddressType.IPv4,
    );
    Expect.equals(text, found.single.address, 'lookup $text');
  }
  asyncEnd();
}
