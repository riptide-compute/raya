// Copyright (c) 2026, SplitClub. Raya (#2154): string interpolation converts
// each part to a string before it evaluates the next one.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.
//
// `"$a${b()}"` evaluates `a`, calls `a.toString()`, then evaluates `b()`. The
// VM evaluated every part first and called the `toString`s afterwards, so a
// throwing `a.toString()` ran after `b()`'s side effects, or not at all when
// `b()` threw (tests/language/string/interpolation_and_buffer_test).
//
// A part whose `toString` can run user code (its static type isn't `String`,
// `num`, `int`, `double`, `bool` or `Null`) is converted on its own, as
// `let s = "${a}" in s`, when a later part can have side effects; the outer
// interpolation then gets a string. Everything else keeps the single batched
// conversion.

import 'package:kernel/ast.dart';
import 'package:kernel/class_hierarchy.dart';
import 'package:kernel/core_types.dart';
import 'package:kernel/type_environment.dart';

void transformLibraries(
  List<Library> libraries,
  CoreTypes coreTypes,
  ClassHierarchy hierarchy,
) {
  final transformer = _ScStringInterpolationTransformer(
    coreTypes,
    TypeEnvironment(coreTypes, hierarchy),
  );
  for (final library in libraries) {
    // User code only; SDK code doesn't rely on the order.
    if (library.importUri.isScheme('dart')) continue;
    transformer.visitLibrary(library);
  }
}

class _ScStringInterpolationTransformer extends RecursiveVisitor {
  final CoreTypes coreTypes;
  final TypeEnvironment typeEnvironment;
  StaticTypeContext? _context;

  _ScStringInterpolationTransformer(this.coreTypes, this.typeEnvironment);

  late final Set<Class> _plainClasses = {
    coreTypes.stringClass,
    coreTypes.numClass,
    coreTypes.intClass,
    coreTypes.doubleClass,
    coreTypes.boolClass,
  };

  @override
  void defaultMember(Member node) {
    _context = StaticTypeContext(node, typeEnvironment);
    super.defaultMember(node);
    _context = null;
  }

  @override
  void visitStringConcatenation(StringConcatenation node) {
    super.visitStringConcatenation(node);
    final context = _context;
    if (context == null) return;
    final parts = node.expressions;
    // Index of the last part whose evaluation may have side effects.
    var lastEffect = -1;
    for (var i = parts.length - 1; i >= 0; i--) {
      if (!_isEffectFree(parts[i])) {
        lastEffect = i;
        break;
      }
    }
    for (var i = 0; i < lastEffect; i++) {
      final part = parts[i];
      if (part is BasicLiteral) continue;
      // A nested interpolation is String-typed, but the VM would flatten its
      // parts into this one.
      if (part is! StringConcatenation && _isPlain(part, context)) continue;
      // `let s = "${part}" in s`: the VM flattens nested interpolations
      // into one, but not through a `let`.
      final variable = SyntheticVariable(
        type: coreTypes.stringNonNullableRawType,
        isFinal: true,
        initializer: StringConcatenation([part])..fileOffset = part.fileOffset,
      )..fileOffset = part.fileOffset;
      parts[i] =
          Let(variable, VariableGet(variable)..fileOffset = part.fileOffset)
            ..fileOffset = part.fileOffset
            ..parent = node;
    }
  }

  bool _isPlain(Expression e, StaticTypeContext context) {
    final type = e.getStaticType(context);
    if (type is NullType || type is NeverType) return true;
    return type is InterfaceType && _plainClasses.contains(type.classNode);
  }

  static bool _isEffectFree(Expression e) =>
      e is BasicLiteral ||
      e is ConstantExpression ||
      e is VariableGet ||
      e is ThisExpression;
}
