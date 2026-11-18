// Copyright (c) 2026, SplitClub. Raya (#2154): `return` in an async function
// awaits a returned future inside `try`.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.
//
// In an `async` function, `return e;` evaluates `e` to `v`, and when `v` is a
// `Future<F>` (`F` the function's future value type) the function awaits it
// before returning. The VM used to chain `v` to the function's result
// instead, so inside `try { return f(); } catch (_) { ... }` an error from
// `f()`'s future escaped the `catch`, and a `finally` ran before that future
// completed. (tests/language/async/return_throw_test.)
//
// This rewrites such returns to `return await e;`, with the await's runtime
// check against `Future<F>`, which is exactly that rule: a `Future<F>` is
// awaited, any other value is returned as is. Only returns inside the body of
// a `try` are rewritten: elsewhere chaining and awaiting can't be told apart,
// so the other returns keep the cheaper chaining. Returns whose static type
// can't hold a `Future<F>` are left alone.

import 'package:kernel/ast.dart';
import 'package:kernel/class_hierarchy.dart';
import 'package:kernel/core_types.dart';
import 'package:kernel/type_environment.dart';

void transformLibraries(
  List<Library> libraries,
  CoreTypes coreTypes,
  ClassHierarchy hierarchy,
) {
  final transformer = _ScAsyncReturnTransformer(coreTypes, hierarchy);
  for (final library in libraries) {
    // User code only; the SDK's own async code is written for the VM.
    if (library.importUri.isScheme('raya')) continue;
    transformer.visitLibrary(library);
  }
}

class _ScAsyncReturnTransformer extends RecursiveVisitor {
  final CoreTypes coreTypes;
  final TypeEnvironment typeEnvironment;
  StaticTypeContext? _context;

  /// The future value type of the enclosing `async` function, or null when
  /// the enclosing function isn't `async`.
  DartType? _futureValueType;

  /// How many `try` bodies of the enclosing function this node is in.
  int _tryDepth = 0;

  _ScAsyncReturnTransformer(this.coreTypes, ClassHierarchy hierarchy)
    : typeEnvironment = TypeEnvironment(coreTypes, hierarchy);

  @override
  void defaultMember(Member node) {
    _context = StaticTypeContext(node, typeEnvironment);
    super.defaultMember(node);
    _context = null;
  }

  @override
  void visitFunctionNode(FunctionNode node) {
    final outerType = _futureValueType;
    final outerDepth = _tryDepth;
    _futureValueType = node.asyncMarker == AsyncMarker.Async
        ? node.emittedValueType
        : null;
    _tryDepth = 0;
    super.visitFunctionNode(node);
    _futureValueType = outerType;
    _tryDepth = outerDepth;
  }

  @override
  void visitTryCatch(TryCatch node) {
    _tryDepth++;
    node.body.accept(this);
    _tryDepth--;
    for (final c in node.catches) {
      c.accept(this);
    }
  }

  @override
  void visitTryFinally(TryFinally node) {
    _tryDepth++;
    node.body.accept(this);
    _tryDepth--;
    node.finalizer.accept(this);
  }

  @override
  void visitReturnStatement(ReturnStatement node) {
    super.visitReturnStatement(node);
    final valueType = _futureValueType;
    final expression = node.expression;
    final context = _context;
    if (valueType == null ||
        _tryDepth == 0 ||
        expression == null ||
        context == null ||
        expression is AwaitExpression) {
      return;
    }
    final futureType = InterfaceType(
      coreTypes.futureClass,
      Nullability.nonNullable,
      [valueType],
    );
    if (!_mayBeFuture(expression.getStaticType(context), futureType)) return;
    final await = AwaitExpression(expression)
      ..fileOffset = expression.fileOffset;
    if (!typeEnvironment.isSubtypeOf(
      expression.getStaticType(context),
      futureType,
    )) {
      await.runtimeCheckType = futureType;
    }
    node.expression = await..parent = node;
  }

  /// Whether a value of static type [type] can be a [futureType] instance.
  bool _mayBeFuture(DartType type, InterfaceType futureType) {
    final DartType nonNull = type.withDeclaredNullability(
      Nullability.nonNullable,
    );
    if (nonNull is DynamicType || nonNull is FutureOrType) return true;
    // A supertype of Future<F> (Object, Future<Object>, ...) or a subtype of
    // Future<Object?> (Future<F>, Future<Never>, ...).
    return typeEnvironment.isSubtypeOf(futureType, nonNull) ||
        typeEnvironment.isSubtypeOf(
          nonNull,
          coreTypes.futureNonNullableRawType,
        );
  }
}
