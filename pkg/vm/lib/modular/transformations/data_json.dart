// Copyright (c) 2026, SplitClub. Raya (SP-016): JSON for data classes.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.
//
// The data-class desugaring (pkg/_fe_analyzer_shared/lib/src/parser/
// raya_data_class.dart) declares `Map<String, Object?> toJson()` and
// `factory C.fromJson(Map<String, Object?> json)` on every non-generic data
// class, marked `@pragma('raya:json')`, with bodies that throw. This
// transformation writes the real bodies from the primary constructor's
// parameter types, so no generated files and no build_runner:
//
// - `int`, `num`, `bool`, `String`, `Object`: as is (checked on decode);
//   `double` also accepts a JSON integer;
// - `DateTime`: an ISO 8601 string;
// - enums: the value's name;
// - a class with `toJson()` / a `fromJson` factory or static (data classes
//   included): nested objects;
// - `List<T>`, `Set<T>`, `Iterable<T>`, `Map<String, T>` of any of these;
// - `T?` of any of these: `null` stays `null`.
//
// Keys are the field names, or snake_case with
// `@pragma('raya:json-keys', 'snake_case')` on the class; one field's key is
// set with `@pragma('raya:json-key', 'name')` on its parameter. A named
// parameter with a default keeps the default when its key is missing. An enum
// with a value named `unknown` decodes names it doesn't know to that value.
//
// A field of any other type makes the generated member throw an
// UnsupportedError that names the field and its type.

import 'package:kernel/ast.dart';
import 'package:kernel/clone.dart' show CloneVisitorNotMembers;
import 'package:kernel/core_types.dart';
import 'package:kernel/src/printer.dart' show defaultAstTextStrategy;

const String jsonPragmaName = 'raya:json';
const String jsonKeysPragmaName = 'raya:json-keys';
const String jsonKeyPragmaName = 'raya:json-key';

void transformLibraries(List<Library> libraries, CoreTypes coreTypes) {
  final transformer = _DataJson(coreTypes);
  for (final library in libraries) {
    if (library.importUri.isScheme('dart')) continue;
    for (final cls in library.classes) {
      transformer.transformClass(cls);
    }
  }
}

/// Thrown while building an expression for a type JSON doesn't support.
class _Unsupported {
  final DartType type;
  _Unsupported(this.type);
}

class _DataJson {
  final CoreTypes coreTypes;

  _DataJson(this.coreTypes);

  /// The class being transformed: closures are placed at its name, because
  /// the synthesized members sit past the end of the file and AOT names
  /// closures by their source location.
  int _offset = TreeNode.noOffset;

  Procedure _internal(String name) =>
      coreTypes.index.getTopLevelProcedure('dart:_internal', name);

  late final Procedure _get = _internal('jsonGet');
  late final Procedure _has = _internal('jsonHas');
  late final Procedure _object = _internal('jsonObject');
  late final Procedure _as = _internal('jsonAs');
  late final Procedure _double = _internal('jsonDouble');
  late final Procedure _dateTime = _internal('jsonDateTime');
  late final Procedure _encodeDateTime = _internal('jsonEncodeDateTime');
  late final Procedure _enum = _internal('jsonEnum');
  late final Procedure _encodeEnum = _internal('jsonEncodeEnum');
  late final Procedure _list = _internal('jsonList');
  late final Procedure _set = _internal('jsonSet');
  late final Procedure _map = _internal('jsonMap');
  late final Procedure _encodeIterable = _internal('jsonEncodeIterable');
  late final Procedure _encodeMap = _internal('jsonEncodeMap');

  late final Class _dateTimeClass = coreTypes.index.getClass(
    'dart:core',
    'DateTime',
  );
  late final Class _setClass = coreTypes.index.getClass('dart:core', 'Set');
  late final Constructor _unsupportedError = coreTypes.index.getConstructor(
    'dart:core',
    'UnsupportedError',
    '',
  );

  DartType get _objectQ => coreTypes.objectNullableRawType;

  String? _pragma(List<Expression> annotations, String name) {
    for (final annotation in annotations) {
      if (annotation is! ConstantExpression) continue;
      final constant = annotation.constant;
      if (constant is! InstanceConstant ||
          constant.classNode != coreTypes.pragmaClass) {
        continue;
      }
      final n = constant.fieldValues[coreTypes.pragmaName.fieldReference];
      if (n is! StringConstant || n.value != name) continue;
      final options =
          constant.fieldValues[coreTypes.pragmaOptions.fieldReference];
      return options is StringConstant ? options.value : '';
    }
    return null;
  }

  void transformClass(Class cls) {
    Procedure? toJson;
    Procedure? fromJson;
    for (final p in cls.procedures) {
      if (_pragma(p.annotations, jsonPragmaName) == null) continue;
      if (p.name.text == 'toJson' && !p.isStatic) toJson = p;
      if (p.name.text == 'fromJson' && p.isFactory) fromJson = p;
    }
    if (toJson == null && fromJson == null) return;
    _offset = cls.fileOffset;
    Constructor? primary;
    for (final c in cls.constructors) {
      if (c.name.text == '') primary = c;
    }
    if (primary == null) return;
    final snake = _pragma(cls.annotations, jsonKeysPragmaName) == 'snake_case';
    final params = <FunctionParameter>[
      ...primary.function.positionalParameters,
      ...primary.function.namedParameters,
    ];
    String key(FunctionParameter p) {
      final name = p.cosmeticName!;
      // `@pragma('raya:json-key', 'name')` on the parameter (or its field).
      String? own = _pragma(p.annotations, jsonKeyPragmaName);
      for (final f in cls.fields) {
        if (f.name.text == name && !f.isStatic) {
          own ??= _pragma(f.annotations, jsonKeyPragmaName);
        }
      }
      if (own != null && own.isNotEmpty) return own;
      return snake ? _snakeCase(name) : name;
    }

    if (toJson != null) _writeToJson(cls, toJson, params, key);
    if (fromJson != null) _writeFromJson(cls, fromJson, primary, key);
  }

  void _setBody(Procedure p, Expression value) {
    p.function.body = ReturnStatement(value)..parent = p.function;
  }

  Expression _throwUnsupported(String message) => Throw(
    ConstructorInvocation(
      _unsupportedError,
      Arguments([StringLiteral(message)]),
    ),
  );

  // ---------------------------------------------------------------- toJson

  void _writeToJson(
    Class cls,
    Procedure toJson,
    List<FunctionParameter> params,
    String Function(FunctionParameter) key,
  ) {
    final entries = <MapLiteralEntry>[];
    for (final p in params) {
      final name = p.cosmeticName!;
      Field? field;
      for (final f in cls.fields) {
        if (f.name.text == name && !f.isStatic) field = f;
      }
      if (field == null) continue;
      final read = InstanceGet(
        InstanceAccessKind.Instance,
        ThisExpression(),
        field.name,
        interfaceTarget: field,
        resultType: field.type,
      );
      try {
        entries.add(
          MapLiteralEntry(StringLiteral(key(p)), _encode(read, field.type)),
        );
      } on _Unsupported catch (e) {
        _setBody(
          toJson,
          _throwUnsupported(
            "${cls.name}.toJson: field '$name' has type ${_typeName(e.type)}, "
            "which Raya JSON doesn't support",
          ),
        );
        return;
      }
    }
    _setBody(
      toJson,
      MapLiteral(
        entries,
        keyType: coreTypes.stringNonNullableRawType,
        valueType: _objectQ,
      ),
    );
  }

  /// [value] (of static type [type]) as a JSON value.
  Expression _encode(Expression value, DartType type) {
    if (type is DynamicType || type is VoidType) return value;
    if (type.nullability == Nullability.nullable) {
      final nonNull = type.withDeclaredNullability(Nullability.nonNullable);
      final tmp = SyntheticVariable(initializer: value, type: type);
      return Let(
        tmp,
        ConditionalExpression(
          EqualsNull(VariableGet(tmp)),
          NullLiteral(),
          _encode(VariableGet(tmp, nonNull), nonNull),
          _objectQ,
        ),
      );
    }
    if (type is! InterfaceType) throw _Unsupported(type);
    final c = type.classNode;
    if (c == coreTypes.intClass ||
        c == coreTypes.doubleClass ||
        c == coreTypes.numClass ||
        c == coreTypes.boolClass ||
        c == coreTypes.stringClass ||
        c == coreTypes.objectClass) {
      return value;
    }
    if (c == _dateTimeClass) {
      return StaticInvocation(_encodeDateTime, Arguments([value]));
    }
    if (c.isEnum) {
      return StaticInvocation(_encodeEnum, Arguments([value]));
    }
    if (c == coreTypes.listClass ||
        c == _setClass ||
        c == coreTypes.iterableClass) {
      final element = type.typeArguments.single;
      return StaticInvocation(
        _encodeIterable,
        Arguments([value, _encoder(element)], types: [element]),
      );
    }
    if (c == coreTypes.mapClass) {
      if (!_isString(type.typeArguments[0])) throw _Unsupported(type);
      final element = type.typeArguments[1];
      return StaticInvocation(
        _encodeMap,
        Arguments([value, _encoder(element)], types: [element]),
      );
    }
    if (c.typeParameters.isEmpty) {
      for (final p in c.procedures) {
        if (p.name.text == 'toJson' &&
            !p.isStatic &&
            p.kind == ProcedureKind.Method &&
            p.function.positionalParameters.isEmpty) {
          return InstanceInvocation(
            InstanceAccessKind.Instance,
            value,
            p.name,
            Arguments([]),
            interfaceTarget: p,
            functionType: p.function.computeThisFunctionType(
              Nullability.nonNullable,
            ),
          );
        }
      }
    }
    throw _Unsupported(type);
  }

  /// `(T x) => <encode x>`.
  Expression _encoder(DartType element) {
    final x = PositionalParameter(
      cosmeticName: 'x',
      type: element,
      isSynthesized: true,
    );
    return FunctionExpression(
      FunctionNode(
        ReturnStatement(_encode(VariableGet(x), element)),
        positionalParameters: [x],
        returnType: _objectQ,
      )..fileOffset = _offset,
    )..fileOffset = _offset;
  }

  // -------------------------------------------------------------- fromJson

  void _writeFromJson(
    Class cls,
    Procedure fromJson,
    Constructor primary,
    String Function(FunctionParameter) key,
  ) {
    final json = fromJson.function.positionalParameters.single;
    final owner = cls.name;
    Expression read(FunctionParameter p) => StaticInvocation(
      _get,
      Arguments([
        VariableGet(json),
        StringLiteral(key(p)),
        StringLiteral(owner),
      ]),
    );
    final positional = <Expression>[];
    final named = <NamedExpression>[];
    try {
      for (final p in primary.function.positionalParameters) {
        positional.add(_decode(read(p), p.type, owner, key(p)));
      }
      for (final p in primary.function.namedParameters) {
        Expression value = _decode(read(p), p.type, owner, key(p));
        final defaultValue = p.defaultValue;
        if (p.hasDeclaredDefaultValue && defaultValue != null) {
          value = ConditionalExpression(
            StaticInvocation(
              _has,
              Arguments([VariableGet(json), StringLiteral(key(p))]),
            ),
            value,
            CloneVisitorNotMembers().clone(defaultValue),
            p.type,
          );
        }
        named.add(NamedExpression(p.parameterName, value));
      }
    } on _Unsupported catch (e) {
      _setBody(
        fromJson,
        _throwUnsupported(
          "$owner.fromJson: a field has type ${_typeName(e.type)}, "
          "which Raya JSON doesn't support",
        ),
      );
      return;
    }
    _setBody(
      fromJson,
      ConstructorInvocation(primary, Arguments(positional, named: named)),
    );
  }

  bool _isString(DartType t) =>
      t is InterfaceType && t.classNode == coreTypes.stringClass;

  /// [value] (an `Object?` from JSON) as a [type].
  Expression _decode(
    Expression value,
    DartType type,
    String owner,
    String key,
  ) {
    if (type is DynamicType) return value;
    Arguments where(List<Expression> leading, {List<DartType>? types}) =>
        Arguments([
          ...leading,
          StringLiteral(owner),
          StringLiteral(key),
        ], types: types ?? const []);
    if (type.nullability == Nullability.nullable) {
      final nonNull = type.withDeclaredNullability(Nullability.nonNullable);
      if (nonNull is InterfaceType &&
          nonNull.classNode == coreTypes.objectClass) {
        return value;
      }
      final tmp = SyntheticVariable(initializer: value, type: _objectQ);
      return Let(
        tmp,
        ConditionalExpression(
          EqualsNull(VariableGet(tmp)),
          NullLiteral(),
          _decode(VariableGet(tmp), nonNull, owner, key),
          type,
        ),
      );
    }
    if (type is! InterfaceType) throw _Unsupported(type);
    final c = type.classNode;
    if (c == coreTypes.doubleClass) {
      return StaticInvocation(_double, where([value]));
    }
    if (c == coreTypes.intClass ||
        c == coreTypes.numClass ||
        c == coreTypes.boolClass ||
        c == coreTypes.stringClass ||
        c == coreTypes.objectClass) {
      return StaticInvocation(_as, where([value], types: [type]));
    }
    if (c == _dateTimeClass) {
      return StaticInvocation(_dateTime, where([value]));
    }
    if (c.isEnum) {
      Field? values;
      for (final f in c.fields) {
        if (f.name.text == 'values' && f.isStatic) values = f;
      }
      // `values` is const: AOT wants its constant, not a field read.
      final init = values?.initializer;
      if (init is! ConstantExpression) throw _Unsupported(type);
      // An enum value named `unknown` (any case) takes names it doesn't know.
      Expression unknown = NullLiteral();
      for (final f in c.fields) {
        final i = f.initializer;
        if (f.isStatic &&
            f.isConst &&
            f.name.text.toLowerCase() == 'unknown' &&
            i is ConstantExpression) {
          unknown = ConstantExpression(i.constant, i.type);
        }
      }
      return StaticInvocation(
        _enum,
        where([
          value,
          ConstantExpression(init.constant, init.type),
          unknown,
        ], types: [type]),
      );
    }
    if (c == coreTypes.listClass || c == coreTypes.iterableClass) {
      final element = type.typeArguments.single;
      return StaticInvocation(
        _list,
        where([value, _decoder(element, owner, key)], types: [element]),
      );
    }
    if (c == _setClass) {
      final element = type.typeArguments.single;
      return StaticInvocation(
        _set,
        where([value, _decoder(element, owner, key)], types: [element]),
      );
    }
    if (c == coreTypes.mapClass) {
      if (!_isString(type.typeArguments[0])) throw _Unsupported(type);
      final element = type.typeArguments[1];
      return StaticInvocation(
        _map,
        where([value, _decoder(element, owner, key)], types: [element]),
      );
    }
    if (c.typeParameters.isEmpty) {
      for (final p in c.procedures) {
        if (p.name.text == 'fromJson' &&
            (p.isFactory || p.isStatic) &&
            p.function.positionalParameters.length == 1) {
          return StaticInvocation(
            p,
            Arguments([
              StaticInvocation(
                _object,
                Arguments([value, StringLiteral(owner), StringLiteral(key)]),
              ),
            ]),
          );
        }
      }
    }
    throw _Unsupported(type);
  }

  /// `(Object? x) => <decode x>`.
  Expression _decoder(DartType element, String owner, String key) {
    final x = PositionalParameter(
      cosmeticName: 'x',
      type: _objectQ,
      isSynthesized: true,
    );
    return FunctionExpression(
      FunctionNode(
        ReturnStatement(_decode(VariableGet(x), element, owner, key)),
        positionalParameters: [x],
        returnType: element,
      )..fileOffset = _offset,
    )..fileOffset = _offset;
  }
}

/// [type] as written in source: `Uri`, `List<Foo>?`.
String _typeName(DartType type) {
  final q = type.nullability == Nullability.nullable ? '?' : '';
  if (type is InterfaceType) {
    final args = type.typeArguments.isEmpty
        ? ''
        : '<${type.typeArguments.map(_typeName).join(', ')}>';
    return '${type.classNode.name}$args$q';
  }
  return type.toText(defaultAstTextStrategy);
}

/// `userId` -> `user_id`, `HTTPCode` -> `http_code`.
String _snakeCase(String name) {
  final out = StringBuffer();
  for (int i = 0; i < name.length; i++) {
    final ch = name[i];
    final lower = ch.toLowerCase();
    final isUpper = ch != lower;
    if (isUpper && i > 0) {
      final prevLower =
          name[i - 1].toLowerCase() == name[i - 1] &&
          name[i - 1].toUpperCase() != name[i - 1];
      final nextLower =
          i + 1 < name.length &&
          name[i + 1].toLowerCase() == name[i + 1] &&
          name[i + 1].toUpperCase() != name[i + 1];
      final prevUpper = name[i - 1] != name[i - 1].toLowerCase();
      if (prevLower || (prevUpper && nextLower)) out.write('_');
    }
    out.write(lower);
  }
  return out.toString();
}
