// Copyright (c) 2023, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'package:kernel/ast.dart';

ReturnStatement createRedirectingFactoryBody(
  Member target,
  List<DartType> typeArguments,
  FunctionNode function, {
  LibraryDependency? deferredDependency,
}) {
  Expression call = _makeForwardingCall(target, typeArguments, function);
  // Raya (#2154): `factory C() = lib.D;` through a deferred `lib` throws
  // until `lib` is loaded, like `lib.D()` would.
  if (deferredDependency != null) {
    call = new Let(
      new SyntheticVariable(
        type: const DynamicType(),
        isFinal: true,
        initializer: new CheckLibraryIsLoaded(deferredDependency)
          ..fileOffset = function.fileOffset,
      ),
      call,
    )..fileOffset = function.fileOffset;
  }
  return new ReturnStatement(call);
}

/// Raya (#2154): whether [factory] is a redirecting factory whose target is
/// reached through a deferred import. Calls to it go through its body (which
/// checks that the library is loaded) instead of straight to the target.
bool redirectsThroughDeferredImport(Member factory) {
  if (factory is! Procedure || !factory.isRedirectingFactory) return false;
  Statement? body = factory.function.body;
  if (body is! ReturnStatement) return false;
  Expression? value = body.expression;
  return value is Let && value.variable.initializer is CheckLibraryIsLoaded;
}

ReturnStatement createRedirectingFactoryErrorBody(String errorMessage) {
  return new ReturnStatement(new InvalidExpression(errorMessage));
}

Expression _makeForwardingCall(
  Member target,
  List<DartType> typeArguments,
  FunctionNode function,
) {
  final List<Expression> positional = function.positionalParameters
      .map<Expression>((v) => new VariableGet(v)..fileOffset = v.fileOffset)
      .toList();
  final List<NamedExpression> named = function.namedParameters
      .map(
        (v) => new NamedExpression(
          v.parameterName,
          new VariableGet(v)..fileOffset = v.fileOffset,
        )..fileOffset = v.fileOffset,
      )
      .toList();
  final Arguments args = new Arguments(
    positional,
    named: named,
    types: typeArguments,
  );
  if (target is Procedure) {
    return new StaticInvocation(target, args)..fileOffset = function.fileOffset;
  } else if (target is Constructor) {
    return new ConstructorInvocation(target, args)
      ..fileOffset = function.fileOffset;
  } else {
    // Coverage-ignore-block(suite): Not run.
    throw 'Unexpected target for redirecting factory:'
        ' ${target.runtimeType} $target';
  }
}
