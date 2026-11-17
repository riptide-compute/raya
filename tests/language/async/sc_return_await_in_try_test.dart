// Copyright (c) 2026, SplitClub. Raya (#2154).
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.

// Inside `try`, `return e;` in an async function awaits `e` when it is a
// `Future<F>`: the `catch` sees the error and `finally` runs after the future
// completes. Any other value is returned as is.

import 'dart:async';

import 'package:expect/async_helper.dart';
import 'package:expect/expect.dart';

final log = <String>[];

Future<int> fails() async {
  await null;
  throw StateError('boom');
}

Future<int> slow(int value) async {
  await Future.delayed(const Duration(milliseconds: 5));
  log.add('slow done');
  return value;
}

Future<int> caught() async {
  try {
    return fails();
  } on StateError {
    return -1;
  }
}

Future<int> finallyAfterFuture() async {
  try {
    return slow(7);
  } finally {
    log.add('finally');
  }
}

Future<int> futureOrValue(FutureOr<int> v) async {
  try {
    return v;
  } catch (_) {
    return -2;
  }
}

Future<Object?> objectFuture(Object? v) async {
  try {
    return v;
  } catch (_) {
    return 'caught';
  }
}

// Outside `try` nothing changes: the error reaches the caller.
Future<int> outsideTry() async {
  return fails();
}

// A closure's `try` belongs to the closure, not to the outer function.
Future<int> closureInTry() async {
  Future<int> inner() async => fails();
  try {
    return await inner();
  } on StateError {
    return -3;
  }
}

void main() {
  asyncTest(() async {
    Expect.equals(-1, await caught());

    log.clear();
    Expect.equals(7, await finallyAfterFuture());
    Expect.listEquals(['slow done', 'finally'], log);

    Expect.equals(3, await futureOrValue(3));
    Expect.equals(4, await futureOrValue(Future.value(4)));
    Expect.equals(-2, await futureOrValue(fails()));

    Expect.equals('caught', await objectFuture(fails()));
    Expect.equals(5, await objectFuture(5));

    await asyncExpectThrows<StateError>(outsideTry());
    Expect.equals(-3, await closureInTry());
  });
}
