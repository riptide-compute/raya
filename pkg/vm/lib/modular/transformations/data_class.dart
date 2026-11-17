// Copyright (c) 2026, SplitClub. Raya: data class equality by content.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.
//
// The data-class desugaring marks the `==` and `hashCode` it synthesizes with
// `@pragma('raya:data')`. They compare fields with `==`, which for `List`,
// `Set` and `Map` is identity. This transformation makes those fields compare
// by content: in `==`, a comparison of such a field becomes
// `dataEquals(a, b)`; in `hashCode`, the field becomes `dataHash(field)`
// (both in raya:_internal: lists in order, sets and maps in any order,
// recursively). Fields of type `Object`, `dynamic` or a type parameter can
// hold collections, so they get the same treatment. Other fields keep `==`.

import 'package:kernel/ast.dart';
import 'package:kernel/core_types.dart';

const String dataPragmaName = 'raya:data';

void transformLibraries(List<Library> libraries, CoreTypes coreTypes) {
  final transformer = _DataEquality(coreTypes);
  for (final library in libraries) {
    if (library.importUri.isScheme('raya')) continue;
    for (final cls in library.classes) {
      for (final p in cls.procedures) {
        if (!_hasPragma(p, coreTypes)) continue;
        if (p.name.text == '==' || p.name.text == 'hashCode') {
          transformer.inHashCode = p.name.text == 'hashCode';
          p.function.body?.transformChildren(transformer);
        }
      }
    }
  }
}

bool _hasPragma(Procedure p, CoreTypes coreTypes) {
  for (final annotation in p.annotations) {
    if (annotation is! ConstantExpression) continue;
    final constant = annotation.constant;
    if (constant is! InstanceConstant ||
        constant.classNode != coreTypes.pragmaClass) {
      continue;
    }
    final name = constant.fieldValues[coreTypes.pragmaName.fieldReference];
    if (name is StringConstant && name.value == dataPragmaName) return true;
  }
  return false;
}

class _DataEquality extends Transformer {
  final CoreTypes coreTypes;
  bool inHashCode = false;

  _DataEquality(this.coreTypes);

  late final Procedure _equals = coreTypes.index.getTopLevelProcedure(
    'raya:_internal',
    'dataEquals',
  );
  late final Procedure _hash = coreTypes.index.getTopLevelProcedure(
    'raya:_internal',
    'dataHash',
  );
  late final Class _setClass = coreTypes.index.getClass('raya:core', 'Set');

  /// Whether a field of [type] can hold a collection.
  bool _deep(DartType type) {
    if (type is DynamicType || type is TypeParameterType) return true;
    if (type is InterfaceType) {
      final c = type.classNode;
      return c == coreTypes.listClass ||
          c == _setClass ||
          c == coreTypes.mapClass ||
          c == coreTypes.iterableClass ||
          c == coreTypes.objectClass;
    }
    return false;
  }

  bool _isDeepField(Expression e) =>
      e is InstanceGet &&
      e.interfaceTarget is Field &&
      _deep((e.interfaceTarget as Field).type);

  @override
  TreeNode visitEqualsCall(EqualsCall node) {
    node.transformChildren(this);
    if (inHashCode) return node;
    if (!_isDeepField(node.left) && !_isDeepField(node.right)) return node;
    return StaticInvocation(_equals, Arguments([node.left, node.right]))
      ..fileOffset = node.fileOffset;
  }

  @override
  TreeNode visitInstanceGet(InstanceGet node) {
    node.transformChildren(this);
    if (!inHashCode ||
        node.receiver is! ThisExpression ||
        !_isDeepField(node)) {
      return node;
    }
    return StaticInvocation(_hash, Arguments([node]))
      ..fileOffset = node.fileOffset;
  }
}
