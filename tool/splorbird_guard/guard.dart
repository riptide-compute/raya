// Splorbird guard (SP-009): runs lib.dart's functions from AOT call sites, before or after applying the patch.
//   guard [patch=<file.bytecode>]
import 'dart:io';

import 'package:dynamic_modules/splorbird.dart';

import 'lib.dart';

Future<void> main(List<String> args) async {
  for (final a in args) {
    if (a.startsWith('patch=')) {
      final n = await applyPatch(File(a.substring(6)).readAsBytesSync());
      print('replaced $n');
    }
  }
  print('version ${version()}');
  print('fib ${fib(20)}');
  print('usesFib ${usesFib(10)}');
  final tearOff = fib;
  print('tear-off ${tearOff(15)}');
  try {
    throwsIn(3);
  } on StateError catch (e, st) {
    final top = st.toString().split('\n').firstWhere((l) => l.contains('throwsIn'), orElse: () => '<no throwsIn frame>');
    print('caught ${e.message} at ${top.contains('throwsIn') ? 'throwsIn' : top}');
  }
  print('throwsIn ${throwsIn(0)}');
  print('allocate ${allocate(200000)}');
  print('callBack ${callBack((i) => i * 3, 1000)}');
  print('typedData ${typedData()}');
  print('withOptional ${withOptional(1.5)} ${withOptional(1.5, 4.0)} ${withOptional(1.5, 4.0, 5.0)}');
  print('withNamed ${withNamed(a: 'x')} ${withNamed(a: 'x', b: 'y')}');
  print('asyncAdd ${await asyncAdd(40, 2)}');
  print('gen ${gen(6).toList()}');
}
