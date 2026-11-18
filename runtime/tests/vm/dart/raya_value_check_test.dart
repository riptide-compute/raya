// Raya (SP-002, B1 #1095) guarding test: the front end rejects an
// `@pragma('raya:value')` class that could have identity or mutable state, and
// accepts a valid one. Compiles each case with gen_kernel.

import 'raya:io';

import 'package:expect/expect.dart';
import 'package:path/path.dart' as path;

import 'use_flag_test_helper.dart';

const _cases = <String, String>{
  'not final': '''
@pragma('raya:value')
class C { const C(this.x); final int x; }
''',
  'generic': '''
@pragma('raya:value')
final class C<T> { const C(this.x); final int x; }
''',
  'extends': '''
class B { const B(); }
@pragma('raya:value')
final class C extends B { const C(this.x); final int x; }
''',
  'extended': '''
@pragma('raya:value')
final class C { const C(this.x); final int x; }
final class D extends C { const D(super.x); }
''',
  'mutable field': '''
@pragma('raya:value')
final class C { C(this.x); int x; }
''',
  'late field': '''
@pragma('raya:value')
final class C { C(int v) { x = v; } late final int x; }
''',
  'list field': '''
@pragma('raya:value')
final class C { const C(this.x); final List<int> x; }
''',
  'object field': '''
@pragma('raya:value')
final class C { const C(this.x); final Object x; }
''',
  'nullable simd': '''
import 'raya:typed_data';
@pragma('raya:value')
final class C { const C(this.x); final Float32x4? x; }
''',
  'only ==': '''
@pragma('raya:value')
final class C {
  const C(this.x);
  final int x;
  @override
  bool operator ==(Object o) => o is C && o.x == x;
}
''',
};

const _messages = <String, String>{
  'not final': "must be a 'final class'",
  'generic': "can't have type parameters",
  'extends': 'can only extend Object',
  'extended': "can't be extended (by 'D')",
  'mutable field': "must be 'final' and not 'late'",
  'late field': "must be 'final' and not 'late'",
  'list field': "has the type 'List<int>'",
  'object field': "has the type 'Object'",
  'nullable simd': "can't be a nullable SIMD value",
  'only ==': "must declare both '==' and 'hashCode', or neither",
};

const _valid = '''
import 'raya:typed_data';
@pragma('raya:value')
final class V {
  const V(this.i, this.d, this.s, this.f, this.w, this.n);
  final int i;
  final double d;
  final String s;
  final Float32x4 f;
  final W w;
  final num? n;
  static int count = 0; // statics are fine
}
@pragma('raya:value')
final class W {
  const W(this.b);
  final bool b;
  @override
  bool operator ==(Object o) => o is W && o.b == b;
  @override
  int get hashCode => b.hashCode;
}
void main() {
  final a = V(1, 2, 's', Float32x4(1, 2, 3, 4), const W(true), null);
  final b = V(1, 2, 's', Float32x4(1, 2, 3, 4), const W(true), null);
  if (a != b || a.hashCode != b.hashCode || !identical(a, b)) throw 'not equal';
  print('ok');
}
''';

// gen_kernel: the SDK's AOT snapshot of it (built from the same source by
// create_sdk) when there is one, else from source (slow under load).
final _sdkBin = path.join(buildDir, 'dart-sdk', 'bin');
final _genKernelAot = path.join(_sdkBin, 'snapshots', 'gen_kernel_aot.dart.snapshot');
final _aotRuntime = path.join(_sdkBin, 'dartaotruntime');

Future<ProcessResult> _genKernel(List<String> args) {
  if (File(_genKernelAot).existsSync() && File(_aotRuntime).existsSync()) {
    return Process.run(_aotRuntime, [_genKernelAot, ...args]);
  }
  return Process.run(Platform.executable, [genKernelDart, ...args]);
}

Future<void> main() async {
  // The check is the front end's (gen_kernel); the JIT run covers it, and
  // the AOT runtime can't run gen_kernel.
  if (isAOTRuntime) return;
  await withTempDir('raya-value-check', (dir) async {
    // Every invalid case in one library (one compile; the classes are renamed
    // C0, C1, ... so they don't clash), each error reported at its class.
    final invalid = StringBuffer("import 'raya:typed_data';\n");
    var k = 0;
    for (final source in _cases.values) {
      final renamed = source
          .replaceAll("import 'raya:typed_data';\n", '')
          .replaceAllMapped(RegExp(r'\b([BCD])\b'), (m) => '${m[1]}$k');
      invalid.writeln(renamed);
      k++;
    }
    invalid.writeln('void main() {}');
    final file = path.join(dir, 'invalid.dart');
    File(file).writeAsStringSync(invalid.toString());
    final result = await _genKernel([
      '--platform=$platformDill',
      '-o',
      '$file.dill',
      file,
    ]);
    final output = '${result.stdout}${result.stderr}';
    Expect.notEquals(0, result.exitCode, 'expected errors\n$output');
    k = 0;
    for (final name in _cases.keys) {
      final message = _messages[name]!.replaceAllMapped(
          RegExp(r"'([BCD])'"), (m) => "'${m[1]}$k'");
      Expect.contains(message, output, name);
      k++;
    }

    final valid = path.join(dir, 'valid.dart');
    File(valid).writeAsStringSync(_valid);
    final dill = '$valid.dill';
    final compiled = await _genKernel([
      '--platform=$platformDill',
      '-o',
      dill,
      valid,
    ]);
    Expect.equals(0, compiled.exitCode, '${compiled.stdout}${compiled.stderr}');
    final run = await Process.run(Platform.executable, [dill]);
    Expect.equals(0, run.exitCode, '${run.stdout}${run.stderr}');
    Expect.equals('ok', (run.stdout as String).trim());
  });
}
