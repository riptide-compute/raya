// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

/// Splart (SP-010, Splorbird): the iOS code-push linker.
///
/// Input: the release's kernel (the program the App Store binary was built
/// from, before TFA), the release record gen_snapshot wrote
/// (`--splorbird-patchable-calls --splorbird-record=<file>`), and the new
/// program's kernel, both built by the same Splart. Output: a patch (bytecode
/// in patch mode, see `SplorbirdPatchFilter`) and a report.
///
/// 1. Match members by stable id (library URI, class, kind, name) and compare
///    a normalized print of each (no file offsets): the changed set.
/// 2. Close over what the release baked in:
///    - functions the release inlined a changed function into;
///    - static release functions with an unboxed calling convention that
///      patched code calls (bytecode can't call them; they run as bytecode
///      too and their AOT callers enter through the unboxed adapter);
///    - release members patched code needs that the release dropped (tree
///      shaken, inlined everywhere): added as new functions;
///    - a new override of a selector the release devirtualized, a new subclass
///      or implementer of a release class, or a layout change of a release
///      class (fields added, removed, retyped; supertypes changed): refused,
///      "ship a release", with the number of functions it would interpret.
/// 3. Emit bytecode for the closed set.
/// 4. Report.
library;

import 'dart:convert';
import 'dart:io' as io;

import 'package:kernel/ast.dart';
import 'package:kernel/binary/ast_from_binary.dart' show BinaryBuilder;
import 'package:kernel/class_hierarchy.dart' show ClassHierarchy;
import 'package:kernel/core_types.dart' show CoreTypes;
import 'package:kernel/target/targets.dart' show TargetFlags;
import 'package:kernel/text/ast_to_text.dart' show Printer;
import 'package:vm/modular/target/vm.dart' show VmTarget;

import 'bytecode_generator.dart' show generateBytecode, SplorbirdPatchFilter;
import 'options.dart' show BytecodeOptions;

/// A release function as the record describes it.
class ReleaseFunction {
  final String id;
  final bool isStatic;
  final int params, optional, typeParams;
  final bool named;

  /// Bit 0: unboxed return, bit 1: unboxed parameters, bit 2: unboxed
  /// record return (not adaptable).
  final int unboxed;
  final List<String> inlined;
  final List<String> devirtualized;

  ReleaseFunction(Map<String, dynamic> j)
    : id = j['id'],
      isStatic = j['static'] == true,
      params = j['params'] ?? 0,
      optional = j['optional'] ?? 0,
      typeParams = j['typeParams'] ?? 0,
      named = j['named'] == true,
      unboxed = j['unboxed'] ?? 0,
      inlined = List<String>.from(j['inlined'] ?? const []),
      devirtualized = List<String>.from(j['devirtualized'] ?? const []);
}

class ReleaseClass {
  final String id;
  final String? superId;
  final bool allocated;
  final List<Map<String, dynamic>> fields;
  final Set<String> functions;

  ReleaseClass(Map<String, dynamic> j)
    : id = j['class'],
      superId = j['super'],
      allocated = j['allocated'] == true,
      fields = List<Map<String, dynamic>>.from(j['fields'] ?? const []),
      functions = Set<String>.from(j['functions'] ?? const []);
}

/// The release record (gen_snapshot --splorbird-record).
class ReleaseRecord {
  final String version;
  final Map<String, ReleaseFunction> compiled = {};
  final Map<String, ReleaseClass> classes = {};

  /// Every function the release kept, by id (what a patch can name).
  final Set<String> retained = {};

  /// id of f -> ids of functions f was inlined into.
  final Map<String, Set<String>> inlinedInto = {};

  ReleaseRecord.parse(String text) : version = _version(text) {
    for (final line in const LineSplitter().convert(text).skip(1)) {
      if (line.isEmpty) continue;
      final j = jsonDecode(line) as Map<String, dynamic>;
      if (j.containsKey('id')) {
        final f = ReleaseFunction(j);
        compiled[f.id] = f;
        for (final callee in f.inlined) {
          (inlinedInto[callee] ??= {}).add(f.id);
        }
      } else if (j.containsKey('class')) {
        final c = ReleaseClass(j);
        classes[c.id] = c;
        retained.addAll(c.functions);
      } else if (j.containsKey('library')) {
        retained.addAll(List<String>.from(j['functions'] ?? const []));
      }
    }
  }

  static String _version(String text) {
    final header = const LineSplitter().convert(text).first;
    if (!header.startsWith('{"splorbird":1,')) {
      throw const FormatException('not a Splorbird release record');
    }
    final m = RegExp(r'"version":"(.*)"}$').firstMatch(header);
    return m?.group(1) ?? '';
  }
}

String _libUri(Library l) => l.importUri.toString();

String classId(Class c) => '${_libUri(c.enclosingLibrary)}::${c.name}';

/// The id the record uses for a member (see SplorbirdWriteId in
/// precompiler.cc). Fields map to their implicit getter.
String memberId(Member m) {
  final cls = m.enclosingClass?.name ?? '';
  final prefix = '${_libUri(m.enclosingLibrary)}::$cls::';
  final name = m.name.text;
  if (m is Constructor) return '${prefix}new:$name';
  if (m is Procedure) {
    if (m.isFactory) return '${prefix}new:$name';
    if (m.isGetter) return '${prefix}get:$name';
    if (m.isSetter) return '${prefix}set:$name';
    return '$prefix$name';
  }
  return '${prefix}get:$name';
}

String setterId(Field f) =>
    '${_libUri(f.enclosingLibrary)}::${f.enclosingClass?.name ?? ''}::set:${f.name.text}';

/// The selector a member answers to (as the record writes devirtualized
/// targets).
String selectorOf(Member m) {
  final name = m.name.text;
  if (m is Procedure && m.isGetter) return 'get:$name';
  if (m is Procedure && m.isSetter) return 'set:$name';
  return name;
}

/// A member's normalized text (no offsets; a fresh name system per member, so
/// synthetic names depend only on the member itself). Equal text = unchanged.
String memberHash(Member m) {
  final buffer = StringBuffer();
  Printer(buffer, showOffsets: false).writeNode(m);
  return buffer.toString();
}

/// Layout and header of a class: what a patch may never change.
String classShape(Class c) {
  final b = StringBuffer()
    ..write(c.isAbstract)
    ..write('|')
    ..write(c.typeParameters.length)
    ..write('|')
    ..write(c.supertype)
    ..write('|')
    ..write(c.mixedInType)
    ..write('|')
    ..write(c.implementedTypes.join(','));
  for (final f in c.fields.where((f) => !f.isStatic)) {
    b
      ..write('|')
      ..write(f.name.text)
      ..write(':')
      ..write(f.type)
      ..write(f.isFinal)
      ..write(f.isLate)
      ..write(f.isCovariantByDeclaration);
  }
  return b.toString();
}

class LinkResult {
  final List<String> changed = [];
  final List<String> added = [];
  final Map<String, String> pulledIn = {}; // id -> why
  final List<String> refused = [];
  int releaseFunctions = 0;
  Set<Member> members = {};
  Set<Library> releaseLibraries = {};
  Set<Class> releaseClasses = {};
  List<Library> libraries = [];

  bool get ok => refused.isEmpty;

  Map<String, Object?> toJson() => {
    'ok': ok,
    'changed': changed,
    'added': added,
    'pulledIn': pulledIn,
    'refused': refused,
    'interpreted': members.length,
    'releaseFunctions': releaseFunctions,
    'interpretedShare': releaseFunctions == 0
        ? 0
        : (changed.length + pulledIn.length) / releaseFunctions,
  };

  String summary() {
    final b = StringBuffer();
    final share = releaseFunctions == 0
        ? 0
        : 100 * (changed.length + pulledIn.length) / releaseFunctions;
    b.writeln(
      'Splorbird link: ${changed.length} changed, ${added.length} added, '
      '${pulledIn.length} more interpreted '
      '(${share.toStringAsFixed(2)}% of ${releaseFunctions} release functions)',
    );
    for (final e in pulledIn.entries) {
      b.writeln('  interpreted ${e.key}: ${e.value}');
    }
    for (final r in refused) {
      b.writeln('  REFUSED: $r');
    }
    if (!ok) b.writeln('Ship a release: this change can\'t be a patch.');
    return b.toString();
  }
}

/// Computes the patch for [next] against [release] and its [record].
LinkResult link(Component release, Component next, ReleaseRecord record) {
  final result = LinkResult()..releaseFunctions = record.compiled.length;
  final releaseMembers = <String, Member>{};
  final releaseClassesById = <String, Class>{};
  final releaseLibs = <String, Library>{};
  for (final lib in release.libraries) {
    if (lib.importUri.isScheme('dart')) continue;
    releaseLibs[_libUri(lib)] = lib;
    for (final m in lib.members) {
      releaseMembers[memberId(m)] = m;
    }
    for (final c in lib.classes) {
      releaseClassesById[classId(c)] = c;
      for (final m in c.members) {
        releaseMembers[memberId(m)] = m;
      }
    }
  }

  final selected = <Member>{};
  final byId = <String, Member>{};
  final releaseClassSet = <Class>{};
  final releaseLibrarySet = <Library>{};
  final newOverrides = <String>{};

  void refuse(String why) => result.refused.add(why);

  final hierarchy = ClassHierarchy(next, CoreTypes(next));
  final appClasses = [
    for (final l in next.libraries)
      if (!l.importUri.isScheme('dart'))
        for (final c in l.classes)
          if (!c.isAbstract) c,
  ];
  Iterable<Member> implementationsOf(Member target, bool isSet) sync* {
    final owner = target.enclosingClass!;
    for (final c in appClasses) {
      if (!hierarchy.isSubInterfaceOf(c, owner)) continue;
      final k = record.classes[classId(c)];
      if (k != null && !k.allocated) continue;
      final m = hierarchy.getDispatchTarget(c, target.name, setter: isSet);
      if (m != null && !m.enclosingLibrary.importUri.isScheme('dart')) yield m;
    }
  }

  for (final lib in next.libraries) {
    if (lib.importUri.isScheme('dart')) continue;
    final uri = _libUri(lib);
    final inRelease = releaseLibs.containsKey(uri);
    if (inRelease) releaseLibrarySet.add(lib);
    void consider(Member m) {
      final id = memberId(m);
      byId[id] = m;
      final old = releaseMembers[id];
      if (m is Field) {
        if (old == null) {
          if (m.isStatic && inRelease) {
            selected.add(m);
          }
          return;
        }
        if (memberHash(m) != memberHash(old)) {
          if (m.isStatic) {
            refuse('$id: a static field\'s declaration or initializer changed');
          } else {
            // Instance field initializers run in the constructors.
            for (final c in m.enclosingClass!.constructors) {
              selected.add(c);
              result.changed.add('${memberId(c)} (initializer of $id)');
            }
          }
        }
        return;
      }
      if (old == null) {
        if (inRelease) {
          selected.add(m);
          result.added.add(id);
          if (m.isInstanceMember) {
            // A new member of a release class that overrides an inherited
            // release member changes dispatch the release compiled.
            final cls = m.enclosingClass!;
            final supers = cls.supertype == null
                ? const <Supertype>[]
                : [cls.supertype!, ...cls.implementedTypes];
            for (final s in supers) {
              for (final sm in s.classNode.members) {
                if (sm.name == m.name && !sm.isAbstract && sm.isInstanceMember) {
                  newOverrides.add(selectorOf(m));
                }
              }
            }
          }
        }
        return;
      }
      if (memberHash(m) != memberHash(old)) {
        selected.add(m);
        result.changed.add(id);
      }
    }

    for (final m in lib.members) {
      consider(m);
    }
    for (final c in lib.classes) {
      final cid = classId(c);
      final oldClass = releaseClassesById[cid];
      if (oldClass == null) {
        // A new class: must not be a subtype of a release app class (AOT
        // type tests and dispatch assume the release's class hierarchy), and
        // only Object below it (so no SDK interface's AOT type tests see it).
        for (final s in [
          if (c.supertype != null) c.supertype!,
          if (c.mixedInType != null) c.mixedInType!,
          ...c.implementedTypes,
        ]) {
          final k = s.classNode;
          if (!k.enclosingLibrary.importUri.isScheme('dart')) {
            refuse(
              '$cid is a new subtype of ${classId(k)}: the release\'s type '
              'tests and dispatch assume its class hierarchy',
            );
          } else if (k.name != 'Object') {
            refuse(
              '$cid is a new subtype of ${classId(k)}; new patch classes may '
              'only extend Object',
            );
          }
        }
        if (inRelease) result.added.add(cid);
        continue;
      }
      releaseClassSet.add(c);
      if (classShape(c) != classShape(oldClass)) {
        var affected = 0;
        for (final k in record.classes.values) {
          if (k.id == cid || k.superId == cid) affected += k.functions.length;
        }
        refuse(
          '$cid changed its layout or supertypes '
          '($affected release functions would need interpreting)',
        );
        continue;
      }
      for (final m in c.members) {
        consider(m);
      }
    }
  }

  // New overrides of devirtualized selectors.
  for (final sel in newOverrides) {
    final users = record.compiled.values
        .where((f) => f.devirtualized.contains(sel))
        .length;
    refuse(
      'a new override of `$sel` (the release devirtualized it in $users '
      'functions; overriding release methods needs a release)',
    );
  }

  // Closure.
  final work = selected.toList();
  void pull(Member m, String why) {
    if (selected.add(m)) {
      result.pulledIn[memberId(m)] = why;
      work.add(m);
    }
  }

  while (work.isNotEmpty) {
    final m = work.removeLast();
    final id = memberId(m);
    // Inlined copies of a changed function.
    for (final callerId in record.inlinedInto[id] ?? const <String>{}) {
      final caller = byId[callerId];
      if (caller == null) {
        refuse('$callerId inlined $id but is gone from the new program');
        continue;
      }
      if (!selected.contains(caller)) pull(caller, 'inlined $id');
    }
    if (m is Field) continue;
    // What the patched code references.
    m.accept(
      _References((
        target, {
        required bool isSet,
        bool isInit = false,
        bool isInterface = false,
      }) {
        final lib = target.enclosingLibrary;
        if (lib.importUri.isScheme('dart')) return;
        if (isInterface && target.enclosingClass != null) {
          // An interface call from bytecode dispatches at run time: every
          // implementation in an allocated release class must exist there.
          for (final impl in implementationsOf(target, isSet)) {
            final iid = memberId(impl);
            if (impl is Field) continue; // Accessors are kept (SP-010).
            if (!selected.contains(impl) && !record.retained.contains(iid)) {
              pull(impl, 'implements ${selectorOf(target)} called by $id; '
                  'the release dropped it');
            }
          }
        }
        if (target.isAbstract) return;
        if (target is Field) {
          if (target.isStatic) return; // Static fields resolve by name.
          if (isInit) {
            // Constructors store into the Field directly (by offset).
            final k = record.classes[classId(target.enclosingClass!)];
            final kept =
                k?.fields.any((f) => f['name'] == target.name.text) ?? false;
            if (!kept && !selected.contains(target)) {
              refuse(
                '$id initializes ${target.enclosingClass?.name}.'
                '${target.name.text}, which the release removed',
              );
            }
            return;
          }
          final getter = memberId(target);
          final needed = isSet ? setterId(target) : getter;
          if (!record.retained.contains(needed) &&
              !(selected.contains(target))) {
            refuse(
              '$id uses field ${target.enclosingClass?.name}.${target.name.text}, '
              'which the release doesn\'t keep (${isSet ? 'set' : 'get'})',
            );
          }
          return;
        }
        final tid = memberId(target);
        if (target is Constructor) {
          final k = record.classes[classId(target.enclosingClass)];
          if (k != null && !k.allocated) {
            refuse(
              '$id allocates ${classId(target.enclosingClass)}, which the '
              'release never allocates (its AOT code assumes no instances)',
            );
          }
        }
        if (selected.contains(target)) return;
        final rf = record.compiled[tid];
        if (!record.retained.contains(tid)) {
          if (releaseMembers.containsKey(tid) || byId.containsKey(tid)) {
            pull(target, 'used by $id; the release dropped it');
          }
          return;
        }
        if (rf != null) {
          if ((rf.unboxed & 4) != 0) {
            refuse('$id calls $tid, which returns an unboxed record');
            return;
          }
          if (rf.unboxed != 0 && rf.isStatic) {
            pull(target, 'unboxed calling convention, called by $id');
          }
          final fn = target.function;
          if (fn != null && target is Procedure && !target.isFactory) {
            final params =
                fn.positionalParameters.length +
                fn.namedParameters.length +
                (target.isInstanceMember || target is Constructor ? 1 : 0);
            if (params != rf.params) {
              refuse(
                '$id calls $tid, whose parameters the release optimized away '
                '(${rf.params} kept of $params)',
              );
            }
          }
        }
      }),
    );
  }

  for (final m in selected) {
    if (m is Field) continue;
    final rf = record.compiled[memberId(m)];
    if (rf != null && (rf.unboxed & 4) != 0) {
      refuse('${memberId(m)} returns an unboxed record; it can\'t be patched');
    }
  }

  result
    ..members = selected
    ..releaseLibraries = releaseLibrarySet
    ..releaseClasses = releaseClassSet
    ..libraries = [
      for (final lib in next.libraries)
        if (!lib.importUri.isScheme('dart') &&
            (!releaseLibrarySet.contains(lib) ||
                selected.any((m) => m.enclosingLibrary == lib)))
          lib,
    ];
  return result;
}

/// Calls back with every app member a member's body references.
class _References extends RecursiveVisitor {
  final void Function(
    Member target, {
    required bool isSet,
    bool isInit,
    bool isInterface,
  })
  onTarget;
  _References(this.onTarget);

  void _hit(
    Member? m, {
    bool isSet = false,
    bool isInit = false,
    bool isInterface = false,
  }) {
    if (m != null) {
      onTarget(m, isSet: isSet, isInit: isInit, isInterface: isInterface);
    }
  }

  @override
  void visitStaticInvocation(StaticInvocation node) {
    _hit(node.target);
    super.visitStaticInvocation(node);
  }

  @override
  void visitStaticGet(StaticGet node) {
    _hit(node.target);
    super.visitStaticGet(node);
  }

  @override
  void visitStaticTearOff(StaticTearOff node) {
    _hit(node.target);
    super.visitStaticTearOff(node);
  }

  @override
  void visitStaticSet(StaticSet node) {
    _hit(node.target, isSet: true);
    super.visitStaticSet(node);
  }

  @override
  void visitConstructorInvocation(ConstructorInvocation node) {
    _hit(node.target);
    super.visitConstructorInvocation(node);
  }

  @override
  void visitSuperMethodInvocation(SuperMethodInvocation node) {
    _hit(node.interfaceTarget);
    super.visitSuperMethodInvocation(node);
  }

  @override
  void visitSuperPropertyGet(SuperPropertyGet node) {
    _hit(node.interfaceTarget);
    super.visitSuperPropertyGet(node);
  }

  @override
  void visitSuperPropertySet(SuperPropertySet node) {
    _hit(node.interfaceTarget, isSet: true);
    super.visitSuperPropertySet(node);
  }

  @override
  void visitInstanceGet(InstanceGet node) {
    _hit(node.interfaceTarget, isInterface: true);
    super.visitInstanceGet(node);
  }

  @override
  void visitInstanceSet(InstanceSet node) {
    _hit(node.interfaceTarget, isSet: true, isInterface: true);
    super.visitInstanceSet(node);
  }

  @override
  void visitInstanceInvocation(InstanceInvocation node) {
    _hit(node.interfaceTarget, isInterface: true);
    super.visitInstanceInvocation(node);
  }

  @override
  void visitInstanceTearOff(InstanceTearOff node) {
    _hit(node.interfaceTarget, isInterface: true);
    super.visitInstanceTearOff(node);
  }

  @override
  void visitRedirectingInitializer(RedirectingInitializer node) {
    _hit(node.target);
    super.visitRedirectingInitializer(node);
  }

  @override
  void visitSuperInitializer(SuperInitializer node) {
    _hit(node.target);
    super.visitSuperInitializer(node);
  }

  @override
  void visitFieldInitializer(FieldInitializer node) {
    _hit(node.field, isSet: true, isInit: true);
    super.visitFieldInitializer(node);
  }
}

/// Loads [dill]; adds [platform] first when the dill doesn't link it.
Component _load(String platform, String dill) {
  final component = Component();
  BinaryBuilder(io.File(dill).readAsBytesSync()).readComponent(component);
  if (component.libraries.any((l) => l.importUri.toString() == 'dart:core')) {
    return component;
  }
  final withPlatform = Component();
  BinaryBuilder(io.File(platform).readAsBytesSync()).readComponent(withPlatform);
  BinaryBuilder(io.File(dill).readAsBytesSync()).readComponent(withPlatform);
  return withPlatform;
}

/// Links and writes the patch. Returns 0 when a patch was written, 1 when the
/// change can't be a patch (the report says why), 2 on bad input.
int splorbirdLink({
  required String platform,
  required String releaseDill,
  required String recordPath,
  required String nextDill,
  required String output,
  String? reportPath,
  void Function(String) log = print,
}) {
  final record = ReleaseRecord.parse(io.File(recordPath).readAsStringSync());
  final release = _load(platform, releaseDill);
  final next = _load(platform, nextDill);
  final result = link(release, next, record);
  if (reportPath != null) {
    io.File(reportPath).writeAsStringSync(
      const JsonEncoder.withIndent('  ').convert(result.toJson()),
    );
  }
  log(result.summary().trimRight());
  if (!result.ok) return 1;

  final coreTypes = CoreTypes(next);
  final hierarchy = ClassHierarchy(next, coreTypes);
  final target = VmTarget(TargetFlags());
  final options = BytecodeOptions(enableAsserts: false)
    ..emitSourcePositions = true;
  final sink = io.File(output).openSync(mode: io.FileMode.write);
  final chunks = <int>[];
  generateBytecode(
    next,
    _ListSink(chunks),
    options: options,
    libraries: result.libraries,
    coreTypes: coreTypes,
    hierarchy: hierarchy,
    target: target,
    extraLoadedLibraries: next.libraries
        .where((l) => !result.libraries.contains(l))
        .toSet(),
    splorbird: SplorbirdPatchFilter(
      result.releaseLibraries,
      result.releaseClasses,
      result.members,
    ),
  );
  // Integrity trailer: "SPB1" + FNV-1a 64 of the payload, little endian
  // (Splorbird::ApplyPatch checks it; the updater checks the signature).
  var hash = 0xcbf29ce484222325;
  for (final b in chunks) {
    hash = (hash ^ b) * 0x100000001b3;
  }
  final trailer = <int>[0x53, 0x50, 0x42, 0x31];
  for (var i = 0; i < 8; i++) {
    trailer.add((hash >> (8 * i)) & 0xff);
  }
  sink
    ..writeFromSync(chunks)
    ..writeFromSync(trailer)
    ..closeSync();
  log('Splorbird patch: ${chunks.length} bytes, ${result.members.length} '
      'functions as bytecode -> $output');
  return 0;
}

class _ListSink implements Sink<List<int>> {
  final List<int> out;
  _ListSink(this.out);
  @override
  void add(List<int> data) => out.addAll(data);
  @override
  void close() {}
}
