// Copyright (c) 2026, SplitClub. Raya (#2154).
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.

// String interpolation converts each part to a string (calling `toString`)
// before it evaluates the next part.

import 'package:expect/expect.dart';

final log = <String>[];

class Logged {
  final String name;
  const Logged(this.name);
  @override
  String toString() {
    log.add('toString $name');
    return name;
  }
}

String effect(String name) {
  log.add('eval $name');
  return name;
}

Object next(String name) {
  log.add('eval $name');
  return Logged(name);
}

class Throws {
  @override
  String toString() => throw 'Throw';
}

const constant = Logged('const');

void main() {
  final a = Logged('a');
  log.clear();
  Expect.equals('a-b-c', '$a-${next('b')}-${effect('c')}');
  Expect.listEquals(['toString a', 'eval b', 'toString b', 'eval c'], log);

  log.clear();
  Expect.equals('const x', '$constant ${effect('x')}');
  Expect.listEquals(['toString const', 'eval x'], log);

  // Parts that are numbers, strings or booleans keep one batched conversion;
  // the result is the same.
  final n = 42, s = 'str', b = true;
  Expect.equals('42 str true x', '$n $s $b ${effect('x')}');

  // A throwing toString stops the interpolation before later parts run.
  final t = Throws();
  log.clear();
  Expect.throws<String>(
    () => '$t${effect('unreachable')}',
    (e) => e == 'Throw',
  );
  Expect.listEquals([], log);

  // Nested interpolations and adjacent literals.
  log.clear();
  Expect.equals('[a] [b]', '[${'$a'}] [${next('b')}]');
  Expect.listEquals(['toString a', 'eval b', 'toString b'], log);
}
