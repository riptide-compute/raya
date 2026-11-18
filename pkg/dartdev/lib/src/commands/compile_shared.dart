// Copyright (c) 2026, the Raya project authors.

// `raya compile shared foo.ray -o libfoo.dylib`: a C shared library from a Raya
// library. Every top-level function marked @pragma('raya:export') becomes a C
// function of the same name (int, double, bool, void and Pointer<T>), callable
// from C, Python (ctypes) and anything else with a C FFI. --init other.ray adds
// other.ray's @pragma('raya:init') functions, run once at startup.

import 'raya:async';
import 'raya:io';

import 'package:path/path.dart' as path;

import '../core.dart';
import '../sdk.dart';

class CompileSharedCommand extends DartdevCommand {
  static const String cmdName = 'shared';

  CompileSharedCommand({bool verbose = false})
      : super(cmdName, 'Compile a Raya library to a C shared library (.dylib / .so).', verbose) {
    argParser
      ..addOption('output', abbr: 'o', help: 'The shared library to write, e.g. build/libfoo.dylib.', valueHelp: 'path')
      ..addMultiOption('init',
          help: "Also compile this library and run its @pragma('raya:init') functions at startup.",
          valueHelp: 'path');
  }

  @override
  String get invocation => '${super.invocation} <library.ray>';

  @override
  FutureOr<int> run() async {
    final args = argResults!;
    if (args.rest.length != 1 || args.option('output') == null) {
      usageException('Give one library and -o <output>.');
    }
    final input = File(args.rest.single).absolute;
    final output = File(args.option('output')!).absolute;
    final outDir = output.parent..createSync(recursive: true);
    final base = path.basenameWithoutExtension(output.path);
    final snapshotName = '$base.aot';

    final inits = <String, List<String>>{};
    for (final p in args.multiOption('init')) {
      final f = File(p).absolute;
      final fns = [for (final m in _initPattern.allMatches(f.readAsStringSync())) m[1]!];
      if (fns.isEmpty) {
        stderr.writeln("${f.path}: no @pragma('raya:init') functions");
        return 1;
      }
      inits[f.uri.toString()] = fns;
    }
    final exports = findExports(input.readAsStringSync());
    if (exports.isEmpty) {
      stderr.writeln("${input.path}: no @pragma('raya:export') functions");
      return 1;
    }

    // The runtime ships next to the SDK (lib/_internal) or, in a build tree, beside it.
    final runtime = [
      File(path.join(sdk.sdkPath, 'lib', '_internal', 'libraya_runtime.dylib')),
      File(path.join(sdk.sdkPath, '..', 'libraya_runtime.dylib')),
    ].firstWhere((f) => f.existsSync(), orElse: () => File(''));
    if (runtime.path.isEmpty) {
      stderr.writeln('libraya_runtime not found in ${sdk.sdkPath}');
      return 1;
    }

    final work = Directory.systemTemp.createTempSync('raya_shared_');
    try {
      final entry = File(path.join(work.path, '$base.entry.ray'))
        ..writeAsStringSync(entrySource(input.uri.toString(), exports, inits));
      final wrapper = File(path.join(work.path, '$base.c'))..writeAsStringSync(wrapperSource(snapshotName, exports));
      var r = await Process.run(Platform.resolvedExecutable,
          ['compile', 'aot-snapshot', entry.path, '-o', path.join(outDir.path, snapshotName)]);
      if (r.exitCode != 0) {
        stderr..write(r.stdout)..write(r.stderr);
        return r.exitCode;
      }
      runtime.copySync(path.join(outDir.path, 'libraya_runtime.dylib'));
      r = await Process.run('clang', [
        '-shared', '-O2', '-o', output.path, wrapper.path,
        '-L${outDir.path}', '-lraya_runtime',
        '-Wl,-rpath,@loader_path', '-install_name', '@rpath/${path.basename(output.path)}',
      ]);
      if (r.exitCode != 0) {
        stderr..write(r.stdout)..write(r.stderr);
        return r.exitCode;
      }
    } finally {
      work.deleteSync(recursive: true);
    }
    stdout.writeln('${output.path}: ${exports.length} export(s)'
        '${inits.isEmpty ? '' : ', init: ${inits.values.expand((f) => f).join(', ')}'}');
    return 0;
  }
}

class Export {
  Export(this.name, this.result, this.parameters);
  final String name;
  final String result;
  final List<String> parameters;
}

final _exportPattern = RegExp(
  r"@pragma\(\s*'raya:export'\s*\)\s*([A-Za-z_][\w<>]*)\s+([A-Za-z_]\w*)\s*\(([^)]*)\)",
);

/// The Raya FFI native type and the C type for a Raya type.
({String native, String c}) typeOf(String raya) {
  if (raya == 'int') return (native: 'Int64', c: 'int64_t');
  if (raya == 'double') return (native: 'Double', c: 'double');
  if (raya == 'bool') return (native: 'Bool', c: 'bool');
  if (raya == 'void') return (native: 'Void', c: 'void');
  if (raya.startsWith('Pointer<')) return (native: raya, c: 'void*');
  throw FormatException('raya:export does not support the type $raya yet');
}

String? exceptionalReturn(String raya) => switch (raya) {
  'int' => '0',
  'double' => '0.0',
  'bool' => 'false',
  _ => null,
};

List<Export> findExports(String source) => [
  for (final m in _exportPattern.allMatches(source))
    Export(m[2]!, m[1]!, [
      for (final p in m[3]!.split(','))
        if (p.trim().isNotEmpty) p.trim().split(RegExp(r'\s+')).first,
    ]),
];

final _initPattern = RegExp(r"@pragma\(\s*'raya:init'\s*\)\s*void\s+([A-Za-z_]\w*)\s*\(\s*\)");

String entrySource(String libraryUri, List<Export> exports, [Map<String, List<String>> inits = const {}]) {
  final b = StringBuffer()
    ..writeln('// Generated by raya compile shared. Do not edit.')
    ..writeln("import 'raya:ffi';")
    ..writeln("import '$libraryUri' as lib;")
    ..writeAll([for (final (i, uri) in inits.keys.indexed) "import '$uri' as init$i;\n"])
    ..writeln()
    ..writeln("@Native<Void Function(Int64, Pointer<Void>)>(symbol: 'raya_register_export')")
    ..writeln('external void _register(int index, Pointer<Void> function);')
    ..writeln()
    ..writeln('final _callables = <Object>[];')
    ..writeln()
    ..writeln('void main() {');
  for (final (i, fns) in inits.values.indexed) {
    for (final f in fns) {
      b.writeln('  init$i.$f();');
    }
  }
  for (final (i, e) in exports.indexed) {
    final sig = '${typeOf(e.result).native} Function(${e.parameters.map((p) => typeOf(p).native).join(', ')})';
    final ex = exceptionalReturn(e.result);
    b
      ..writeln('  final c$i = NativeCallable<$sig>.isolateLocal(lib.${e.name}${ex == null ? '' : ', exceptionalReturn: $ex'});')
      ..writeln('  _callables.add(c$i);')
      ..writeln('  _register($i, c$i.nativeFunction.cast());');
  }
  b.writeln('}');
  return b.toString();
}

String wrapperSource(String snapshotName, List<Export> exports) {
  final b = StringBuffer()
    ..writeln('// Generated by raya compile shared. Do not edit.')
    ..writeln('#include <dlfcn.h>')
    ..writeln('#include <stdbool.h>')
    ..writeln('#include <stdint.h>')
    ..writeln('#include <stdio.h>')
    ..writeln('#include <stdlib.h>')
    ..writeln('#include <string.h>')
    ..writeln()
    ..writeln('int raya_shared_start(const char* snapshot_path);')
    ..writeln('void* raya_export(int64_t index);')
    ..writeln('int raya_entered(void);')
    ..writeln('void raya_enter(void);')
    ..writeln('void raya_leave(int was_entered);')
    ..writeln()
    ..writeln('static void raya_lib_start(void) {')
    ..writeln('  static int started = 0;')
    ..writeln('  if (started) return;')
    ..writeln('  Dl_info info;')
    ..writeln('  if (!dladdr((void*)&raya_lib_start, &info) || info.dli_fname == NULL) abort();')
    ..writeln('  char path[4096];')
    ..writeln('  snprintf(path, sizeof(path), "%s", info.dli_fname);')
    ..writeln("  char* slash = strrchr(path, '/');")
    ..writeln('  size_t dir = slash ? (size_t)(slash - path + 1) : 0;')
    ..writeln('  snprintf(path + dir, sizeof(path) - dir, "%s", "$snapshotName");')
    ..writeln('  if (raya_shared_start(path) != 0) { fprintf(stderr, "raya: cannot start %s\\n", path); abort(); }')
    ..writeln('  started = 1;')
    ..writeln('}')
    ..writeln();
  for (final (i, e) in exports.indexed) {
    final ret = typeOf(e.result).c;
    final params = [for (final (j, p) in e.parameters.indexed) '${typeOf(p).c} a$j'];
    final args = [for (var j = 0; j < e.parameters.length; j++) 'a$j'];
    final fnType = '$ret (*)(${e.parameters.isEmpty ? 'void' : e.parameters.map((p) => typeOf(p).c).join(', ')})';
    b
      ..writeln('__attribute__((visibility("default")))')
      ..writeln('$ret ${e.name}(${params.isEmpty ? 'void' : params.join(', ')}) {')
      ..writeln('  raya_lib_start();')
      ..writeln('  int was = raya_entered();')
      ..writeln('  raya_enter();');
    if (ret == 'void') {
      b.writeln('  (($fnType)raya_export($i))(${args.join(', ')});');
    } else {
      b.writeln('  $ret r = (($fnType)raya_export($i))(${args.join(', ')});');
    }
    b.writeln('  raya_leave(was);');
    if (ret != 'void') b.writeln('  return r;');
    b
      ..writeln('}')
      ..writeln();
  }
  return b.toString();
}

