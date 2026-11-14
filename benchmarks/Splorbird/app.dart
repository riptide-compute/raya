// Splorbird prototype app: runs the kernels from AOT code, optionally after applying a patch.
//   app [all|<kernel>] [patch=<file.bytecode>] [mode=replace|direct] [runs=<n>]
// mode=replace (Splart SP-009): the patch's functions replace the release's; the same call sites now run bytecode.
// mode=direct: the patch's functions are called through closures (stock dynamic modules, no replacement).
import 'dart:io';
import 'dart:typed_data';

import 'package:dynamic_modules/dynamic_modules.dart';

import 'package:dynamic_modules/splorbird.dart';

import 'kernels.dart';

var _runs = 7;

void _bench(String name, int ops, double Function() body) {
  var sum = body(); // warm-up
  var best = double.infinity;
  final sw = Stopwatch();
  for (var r = 0; r < _runs; r++) {
    sw
      ..reset()
      ..start();
    sum = body();
    sw.stop();
    final ns = sw.elapsedMicroseconds * 1000.0;
    if (ns < best) best = ns;
  }
  print('$name\t${(best / ops).toStringAsFixed(3)}\t${sum.toStringAsPrecision(6)}');
}

Future<void> main(List<String> args) async {
  var only = 'all';
  String? patch;
  var mode = 'replace';
  for (final a in args) {
    if (a.startsWith('patch=')) {
      patch = a.substring(6);
    } else if (a.startsWith('mode=')) {
      mode = a.substring(5);
    } else if (a.startsWith('runs=')) {
      _runs = int.parse(a.substring(5));
    } else {
      only = a;
    }
  }
  // Kernel name -> function called by the benchmark. Static calls by default.
  final fns = <String, double Function()>{
    'mat4/scalar': () => matScalar(),
    'mat4/simd': () => matSimd(),
    'particles_soa/scalar': () => soaScalar(),
    'particles_soa/simd': () => soaSimd(),
    'particles_aos/scalar': () => aosScalar(),
    'particles_aos/simd': () => aosSimd(),
    'particles_aos/objects': () => aosObjects(),
    'slerp/scalar': () => slerpScalar(),
    'cull/scalar': () => cullScalar(),
    'cull/simd': () => cullSimd(),
    'skin/scalar': () => skinScalar(),
    'skin/simd': () => skinSimd(),
    'hash/open': () => hashOpen(),
    'hash/map': () => hashMap(),
    'calls/static': () => callsStatic(),
    'calls/virtual': () => callsVirtual(),
    'calls/closure': () => callsClosure(),
  };
  if (patch != null) {
    final bytes = File(patch).readAsBytesSync();
    final t = Stopwatch()..start();
    if (mode == 'replace') {
      final n = await applyPatch(bytes);
      print('# applied $patch: $n functions replaced in ${t.elapsedMicroseconds} us');
    } else {
      final pairs = (await loadModuleFromBytes(Uint8List.fromList(bytes))) as List;
      print('# loaded $patch in ${t.elapsedMicroseconds} us; calling its functions directly');
      final byName = <String, double Function()>{
        for (var i = 0; i + 2 < pairs.length; i += 3) if (pairs[i + 2] is double Function()) pairs[i] as String: pairs[i + 2] as double Function(),
      };
      for (final e in fns.keys.toList()) {
        final f = byName[e];
        if (f != null) fns[e] = f;
      }
    }
  }
  print('# version: ${version()}');
  bool want(String n) => only == 'all' || only == n || n.startsWith('$only/');
  void run(String name, int ops, void Function() init) {
    if (!want(name)) return;
    init();
    _bench(name, ops, fns[name]!);
  }

  run('mat4/scalar', kMatN, kMatInit);
  run('mat4/simd', kMatN, kMatInit);
  run('particles_soa/scalar', kPN * kPSteps, kParticlesInit);
  run('particles_soa/simd', kPN * kPSteps, kParticlesInit);
  run('particles_aos/scalar', kPN * kPSteps, kAosInit);
  run('particles_aos/simd', kPN * kPSteps, kAosInit);
  run('particles_aos/objects', kPN * kPSteps, kObjsInit);
  run('slerp/scalar', kQN, kQuatInit);
  run('cull/scalar', kBN * kBPasses, kCullInit);
  run('cull/simd', kBN * kBPasses, kCullInit);
  run('skin/scalar', kVN * kVPasses, kSkinInit);
  run('skin/simd', kVN * kVPasses, kSkinInit);
  run('hash/open', 2 * kHN, () {});
  run('hash/map', 2 * kHN, () {});
  run('calls/static', 3 * kCallN, () {});
  run('calls/virtual', kCallN, () {});
  run('calls/closure', kCallN, () {});
}
