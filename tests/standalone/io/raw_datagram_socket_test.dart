// Copyright (c) 2013, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import "dart:async";
import "dart:io";
import "dart:typed_data";

import "package:expect/async_helper.dart";
import "package:expect/expect.dart";

class FutureExpect {
  static Future check(Future result, check) =>
      result.then((value) => check(value));
  static Future throws(Future result) => result.then((value) {
    throw new ExpectException(
      "FutureExpect.throws received $value instead of an exception",
    );
  }, onError: (_) => null);
}

testDatagramBroadcastOptions() {
  test(address) {
    asyncStart();
    RawDatagramSocket.bind(address, 0).then((socket) {
      Expect.isFalse(socket.broadcastEnabled);
      socket.broadcastEnabled = true;
      Expect.isTrue(socket.broadcastEnabled);
      socket.broadcastEnabled = false;
      Expect.isFalse(socket.broadcastEnabled);
      asyncEnd();
    });
  }

  test(InternetAddress.loopbackIPv4);
  test(InternetAddress.anyIPv4);
}

testDatagramMulticastOptions() {
  test(address) {
    asyncStart();
    RawDatagramSocket.bind(address, 0).then((socket) {
      Expect.isTrue(socket.multicastLoopback);
      Expect.equals(1, socket.multicastHops);
      Expect.throws(() => socket.multicastInterface);

      socket.multicastLoopback = false;
      socket.multicastHops = 4;
      Expect.isFalse(socket.multicastLoopback);
      Expect.equals(4, socket.multicastHops);
      Expect.throws(() => socket.multicastInterface = null);

      socket.multicastLoopback = true;
      socket.multicastHops = 1;
      Expect.isTrue(socket.multicastLoopback);
      Expect.equals(1, socket.multicastHops);
      Expect.throws(() => socket.multicastInterface);

      asyncEnd();
    });
  }

  test(InternetAddress.loopbackIPv4);
  test(InternetAddress.anyIPv4);
  test(InternetAddress.loopbackIPv6);
  test(InternetAddress.anyIPv6);
}

testDatagramSocketReuseAddress() {
  test(address, reuseAddress) {
    asyncStart();
    RawDatagramSocket.bind(
      address,
      0,
      reuseAddress: reuseAddress,
      reusePort: Platform.isMacOS && reuseAddress,
    ).then((socket) async {
      if (reuseAddress) {
        RawDatagramSocket.bind(
          address,
          socket.port,
          reusePort: Platform.isMacOS,
        ).then((s) => Expect.isTrue(s is RawDatagramSocket)).then(asyncSuccess);
      } else {
        await FutureExpect.throws(RawDatagramSocket.bind(address, socket.port))
            .then(asyncSuccess);
      }
    });
  }

  test(InternetAddress.loopbackIPv4, true);
  test(InternetAddress.loopbackIPv4, false);
  test(InternetAddress.loopbackIPv6, true);
  test(InternetAddress.loopbackIPv6, false);
}

testDatagramSocketTtl() {
  test(address, ttl, shouldSucceed) {
    asyncStart();
    if (shouldSucceed) {
      RawDatagramSocket.bind(address, 0, ttl: ttl).then(asyncSuccess);
    } else {
      Expect.throws(() => RawDatagramSocket.bind(address, 0, ttl: ttl));
      asyncEnd();
    }
  }

  test(InternetAddress.loopbackIPv4, 1, true);
  test(InternetAddress.loopbackIPv4, 255, true);
  test(InternetAddress.loopbackIPv4, 256, false);
  test(InternetAddress.loopbackIPv4, 0, false);
  test(InternetAddress.loopbackIPv4, null, false);

  test(InternetAddress.loopbackIPv6, 1, true);
  test(InternetAddress.loopbackIPv6, 255, true);
  test(InternetAddress.loopbackIPv6, 256, false);
  test(InternetAddress.loopbackIPv6, 0, false);
  test(InternetAddress.loopbackIPv6, null, false);
}

testDatagramSocketMulticastIf() {
  test(address) async {
    asyncStart();
    final socket = await RawDatagramSocket.bind(address, 0);
    RawSocketOption option;
    late int idx;
    if (address.type == InternetAddressType.IPv4) {
      option = RawSocketOption(
        RawSocketOption.levelIPv4,
        RawSocketOption.IPv4MulticastInterface,
        address.rawAddress,
      );
    } else {
      if (!NetworkInterface.listSupported) {
        asyncEnd();
        return;
      }
      var interface = await NetworkInterface.list();
      if (interface.length == 0) {
        asyncEnd();
        return;
      }
      idx = interface[0].index;
      option = RawSocketOption.fromInt(
        RawSocketOption.levelIPv6,
        RawSocketOption.IPv6MulticastInterface,
        idx,
      );
    }

    socket.setRawOption(option);
    final getResult = socket.getRawOption(option);

    if (address.type == InternetAddressType.IPv4) {
      Expect.listEquals(getResult, address.rawAddress);
    } else {
      // RawSocketOption.fromInt() will create a Uint8List(4).
      Expect.equals(
        getResult.buffer.asByteData().getUint32(0, Endian.host),
        idx,
      );
    }

    asyncSuccess(socket);
  }

  test(InternetAddress.loopbackIPv4);
  test(InternetAddress.anyIPv4);
  test(InternetAddress.loopbackIPv6);
  test(InternetAddress.anyIPv6);
}

// Raya (SP-016): the OS may refuse limited broadcast (255.255.255.255) and
// multicast on the external interface: macOS 27 returns EHOSTUNREACH for both
// on Wi-Fi, whatever SO_BROADCAST says (any process, not only Raya's). Such a
// refusal reaches the sender's error stream; the test used to leave that
// stream unheard and waited for a datagram forever.
bool _isNoRoute(Object e) {
  if (e is! SocketException) return false;
  final code = e.osError?.errorCode;
  if (Platform.isMacOS) return code == 65 || code == 51; // EHOSTUNREACH, ENETUNREACH
  if (Platform.isLinux || Platform.isAndroid) return code == 113 || code == 101;
  if (Platform.isWindows) return code == 10065 || code == 10051;
  return false;
}

testBroadcast() {
  test(bindAddress, broadcastAddress, enabled) {
    asyncStart();
    Future.wait([
      RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
      RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
    ]).then((values) {
      late Timer broadcastTimer;
      var sender = values[0];
      var receiver = values[1];
      var done = false;
      void finish() {
        if (done) return;
        done = true;
        sender.close();
        receiver.close();
        broadcastTimer.cancel();
        asyncEnd();
      }

      // On Windows at least the receiver needs to have broadcast
      // enabled whereas on Linux at least the sender needs to.
      receiver.broadcastEnabled = enabled;
      sender.broadcastEnabled = enabled;
      Expect.equals(enabled, sender.broadcastEnabled);
      receiver.listen((event) {
        if (event == RawSocketEvent.read) {
          Expect.isTrue(enabled, "broadcast received with broadcastEnabled false");
          finish();
        }
      }, onError: (e) => Expect.fail("receiver: $e"));
      sender.listen((_) {}, onError: (e) {
        if (enabled) {
          // The host has no route for limited broadcast: delivery can't be
          // observed with it (the directed broadcasts below check delivery),
          // but the refusal must reach the socket's errors.
          Expect.isTrue(
            broadcastAddress.address == "255.255.255.255" && _isNoRoute(e),
            "sender: $e",
          );
          finish();
        }
        // Disabled: the kernel refuses the send (EACCES, or no route on a
        // host without one); the check is that nothing arrives.
      });

      int sendCount = 0;
      send(_) {
        if (done) return;
        int bytes = sender.send(
          new Uint8List(1),
          broadcastAddress,
          receiver.port,
        );
        Expect.isTrue(bytes == 0 || bytes == 1);
        sendCount++;
        if (!enabled && sendCount == 50) finish();
        // Enabled: a datagram or a no-route error within 5 seconds.
        if (enabled && sendCount == 500) Expect.fail("no broadcast and no error");
      }

      broadcastTimer = new Timer.periodic(new Duration(milliseconds: 10), send);
    });
  }

  var broadcast = new InternetAddress("255.255.255.255");
  test(InternetAddress.anyIPv4, broadcast, false);
  test(InternetAddress.anyIPv4, broadcast, true);

  // Raya (SP-016): delivery is checked on each IPv4 network's own broadcast
  // address (192.168.1.255 for 192.168.1.0/24), which the OS routes to the
  // interface even where it refuses limited broadcast.
  asyncStart();
  NetworkInterface.list(type: InternetAddressType.IPv4).then((interfaces) {
    for (final interface in interfaces) {
      for (final address in interface.addresses) {
        final directed = (address as InterfaceAddress).broadcast;
        if (directed == null) continue;
        test(InternetAddress.anyIPv4, directed, false);
        test(InternetAddress.anyIPv4, directed, true);
      }
    }
    asyncEnd();
  });
}

// Raya (SP-016): multicast runs on the loopback interface (IP_MULTICAST_IF and
// the group membership both name it), so it checks delivery on every host,
// independent of what the external network allows.
Future<NetworkInterface> _loopbackInterface(InternetAddressType type) async {
  final interfaces = await NetworkInterface.list(
    includeLoopback: true,
    type: type,
  );
  return interfaces.firstWhere(
    (i) => i.addresses.any((a) => a.isLoopback && a.type == type),
  );
}

testLoopbackMulticast() {
  test(bindAddress, multicastAddress, enabled) async {
    asyncStart();
    final loopback = await _loopbackInterface(multicastAddress.type);
    final values = await Future.wait([
      RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
      RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
    ]);
    late Timer senderTimer;
    var sender = values[0];
    var receiver = values[1];
    var done = false;
    void finish() {
      if (done) return;
      done = true;
      sender.close();
      receiver.close();
      senderTimer.cancel();
      asyncEnd();
    }

    final outgoing = multicastAddress.type == InternetAddressType.IPv4
        ? RawSocketOption(
            RawSocketOption.levelIPv4,
            RawSocketOption.IPv4MulticastInterface,
            InternetAddress.loopbackIPv4.rawAddress,
          )
        : RawSocketOption.fromInt(
            RawSocketOption.levelIPv6,
            RawSocketOption.IPv6MulticastInterface,
            loopback.index,
          );
    sender.setRawOption(outgoing);
    receiver.setRawOption(outgoing);
    sender.joinMulticast(multicastAddress, loopback);
    receiver.joinMulticast(multicastAddress, loopback);
    // On Windows at least the receiver needs to have multicast
    // loop enabled whereas on Linux at least the sender needs to.
    receiver.multicastLoopback = enabled;
    sender.multicastLoopback = enabled;
    Expect.equals(enabled, sender.multicastLoopback);

    receiver.listen((event) {
      if (event == RawSocketEvent.read) {
        var data = receiver.receive();
        Expect.isTrue(
          enabled,
          "multicast received with multicastLoopback false: "
          "${data?.address}:${data?.port}",
        );
        finish();
      }
    }, onError: (e) => Expect.fail("receiver: $e"));
    sender.listen((_) {}, onError: (e) => Expect.fail("sender: $e"));

    int sendCount = 0;
    send(_) {
      if (done) return;
      int bytes = sender.send(
        new Uint8List(1),
        multicastAddress,
        receiver.port,
      );
      Expect.isTrue(bytes == 0 || bytes == 1);
      sendCount++;
      if (!enabled && sendCount == 50) finish();
      if (enabled && sendCount == 500) Expect.fail("no multicast received");
    }

    senderTimer = new Timer.periodic(new Duration(milliseconds: 10), send);
  }

  test(InternetAddress.anyIPv4, new InternetAddress("228.0.0.4"), true);
  test(InternetAddress.anyIPv4, new InternetAddress("228.0.0.4"), false);
  test(InternetAddress.anyIPv4, new InternetAddress("224.0.0.0"), false);
  // TODO(30306): Reenable for Linux
  if (!Platform.isMacOS && !Platform.isLinux) {
    test(InternetAddress.anyIPv6, new InternetAddress("ff11::0"), true);
    test(InternetAddress.anyIPv6, new InternetAddress("ff11::0"), false);
  }
}

testLoopbackMulticastError() {
  var bindAddress = InternetAddress.anyIPv4;
  var multicastAddress = new InternetAddress("228.0.0.4");
  asyncStart();
  Future.wait([
    RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
    RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
  ]).then((values) {
    var sender = values[0];
    var receiver = values[1];
    Expect.throws(() {
      sender.joinMulticast(new InternetAddress("127.0.0.1"));
    }, (e) => e is! TypeError);
    sender.close();
    receiver.close();
    asyncEnd();
  });
}

testSendReceive(InternetAddress bindAddress, int dataSize) {
  asyncStart();

  var total = 1000;

  int receivedSeq = 0;

  var ackSeq = 0;
  Timer? ackTimer;

  Future.wait([
    RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
    RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
  ]).then((values) {
    var sender = values[0];
    var receiver = values[1];
    if (bindAddress.isMulticast) {
      sender.multicastLoopback = true;
      receiver.multicastLoopback = true;
      sender.joinMulticast(bindAddress);
      receiver.joinMulticast(bindAddress);
    }

    Uint8List createDataPackage(int seq) {
      var data = new Uint8List(dataSize);
      (new ByteData.view(data.buffer, 0, 4)).setUint32(0, seq);
      return data;
    }

    Uint8List createAckPackage(int seq) {
      var data = new Uint8List(4);
      new ByteData.view(data.buffer, 0, 4).setUint32(0, seq);
      return data;
    }

    int packageSeq(Datagram datagram) =>
        new ByteData.view((datagram.data as Uint8List).buffer).getUint32(0);

    void sendData(int seq) {
      // Send a datagram acknowledging the received sequence.
      int bytes = sender.send(
        createDataPackage(seq),
        bindAddress,
        receiver.port,
      );
      Expect.isTrue(bytes == 0 || bytes == dataSize);
    }

    void sendAck(address, port) {
      // Send a datagram acknowledging the received sequence.
      int bytes = receiver.send(createAckPackage(receivedSeq), address, port);
      Expect.isTrue(bytes == 0 || bytes == 4);
      // Start a "long" timer for more data.
      ackTimer?.cancel();
      ackTimer = new Timer.periodic(
        new Duration(milliseconds: 100),
        (_) => sendAck(address, port),
      );
    }

    sender.listen((event) {
      switch (event) {
        case RawSocketEvent.read:
          var datagram = sender.receive();
          if (datagram != null) {
            Expect.equals(datagram.port, receiver.port);
            if (!bindAddress.isMulticast) {
              Expect.equals(receiver.address, datagram.address);
            }
            ackSeq = packageSeq(datagram);
            if (ackSeq < total) {
              sender.writeEventsEnabled = true;
            } else {
              sender.close();
              receiver.close();
              ackTimer?.cancel();
              asyncEnd();
            }
          }
          break;
        case RawSocketEvent.write:
          // Send the next package.
          sendData(ackSeq + 1);
          break;
        case RawSocketEvent.closed:
          break;
        default:
          throw "Unexpected event $event";
      }
    });

    receiver.writeEventsEnabled = false;
    receiver.listen((event) {
      switch (event) {
        case RawSocketEvent.read:
          var datagram = receiver.receive();
          if (datagram != null) {
            Expect.equals(datagram.port, sender.port);
            Expect.equals(dataSize, datagram.data.length);
            if (!bindAddress.isMulticast) {
              Expect.equals(receiver.address, datagram.address);
            }
            var seq = packageSeq(datagram);
            if (seq == receivedSeq + 1) {
              receivedSeq = seq;
              sendAck(bindAddress, sender.port);
            }
          }
          break;
        case RawSocketEvent.write:
          throw "Unexpected.write";
          break;
        case RawSocketEvent.closed:
          break;
        default:
          throw "Unexpected event $event";
      }
    });
  });
}

void testTooLarge(InternetAddress bindAddress, int dataSize) {
  asyncStart();
  Future.wait([
    RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
    RawDatagramSocket.bind(bindAddress, 0, reuseAddress: false),
  ]).then((values) {
    var sender = values[0];
    var receiver = values[1];

    if (bindAddress.isMulticast) {
      sender.multicastLoopback = true;
      receiver.multicastLoopback = true;
      sender.joinMulticast(bindAddress);
      receiver.joinMulticast(bindAddress);
    }

    var data = new Uint8List(dataSize);
    sender.listen(
      (event) {
        switch (event) {
          case RawSocketEvent.write:
            final numBytes = sender.send(data, bindAddress, receiver.port);
            Expect.isTrue(
              numBytes == 0 || numBytes == data.length,
              "Unexpected send() result: $numBytes",
            );

            break;
          case RawSocketEvent.closed:
            break;
          default:
            throw "Unexpected event $event";
        }
      },
      onError: (e) {
        sender.close();
        receiver.close();

        Expect.type<SocketException>(e);
        final osError = (e as SocketException).osError!;
        if (Platform.isMacOS) {
          Expect.equals(40, osError.errorCode); // EMSGSIZE
        } else if (Platform.isWindows) {
          Expect.equals(1784, osError.errorCode); // ERROR_INVALID_USER_BUFFER
        } else {}
        asyncEnd();
      },
    );
  });
}

main() {
  testDatagramBroadcastOptions();
  testDatagramMulticastOptions();
  testDatagramSocketReuseAddress();
  testDatagramSocketTtl();
  testDatagramSocketMulticastIf();
  testBroadcast();
  testLoopbackMulticast();
  testLoopbackMulticastError();
  testSendReceive(InternetAddress.loopbackIPv4, 1000);
  testSendReceive(InternetAddress.loopbackIPv6, 1000);
  // On the latest macOS (13.1) the maximum datagram size is <10K:
  // $ sysctl net.inet.udp.maxdgram
  // net.inet.udp.maxdgram: 9216
  if (!Platform.isMacOS) {
    testSendReceive(InternetAddress.loopbackIPv4, 32 * 1024);
    testSendReceive(InternetAddress.loopbackIPv6, 32 * 1024);
    testSendReceive(InternetAddress.loopbackIPv4, 64 * 1024 - 32);
    testSendReceive(InternetAddress.loopbackIPv6, 64 * 1024 - 32);
  }

  // Tests data sizes that won't fit in a UDP datagram.
  testTooLarge(InternetAddress.loopbackIPv4, 64 * 1024 - 1);
  testTooLarge(InternetAddress.loopbackIPv6, 64 * 1024 - 1);

  // The Windows UDP implementation has a fixed sized buffer. Test the case
  // where the data does not fit in that buffer.
  testTooLarge(InternetAddress.loopbackIPv4, 1000000);
  testTooLarge(InternetAddress.loopbackIPv6, 1000000);
}
