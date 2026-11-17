// Copyright (c) 2026, SplitClub. Raya (SP-002): `@pragma('raya:value')`.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.
//
// Value classes have no identity. This transformation makes that a property
// of the program instead of a hope (B1, #1095; B3, #1097):
//
// - Checks (errors at the class or field): a value class is a `final class`
//   that extends Object, has no type parameters and no subclasses, and whose
//   instance fields are all `final`, not `late`, of an immutable type: `int`,
//   `double`, `num`, `bool`, `String`, `Float32x4`, `Float64x2`, `Int32x4` or
//   another value class (nullable or not). It declares both `==` and
//   `hashCode`, or neither.
// - `==` and `hashCode` are generated field-wise when the class declares
//   neither: `other is C && other.f == f && ...` and `Object.hash(f, ...)`.
//   So every value class has its own `==`, and the VM may re-allocate an
//   instance wherever it escapes (RayaValuePhiSplitting).
// - `identical(a, b)` where `a` or `b` has a non-nullable value class as its
//   static type is compiled as `a == b` (evaluation order kept), so identity
//   comparisons of values don't depend on where the VM allocated them. With
//   other static types (`Object`, `dynamic`) `identical` on values stays
//   unspecified, as for numbers and records.
//
// The VM reads the pragma into Class::is_raya_value_class (kernel_loader.cc).
// Stock Dart ignores the pragma: the code still runs, with identity.

import 'package:_fe_analyzer_shared/src/messages/codes.dart'
    show Code, Message;
import 'package:kernel/ast.dart';
import 'package:kernel/class_hierarchy.dart';
import 'package:kernel/core_types.dart';
import 'package:kernel/src/printer.dart' show AstTextStrategy;
import 'package:kernel/target/targets.dart' show DiagnosticReporter;
import 'package:kernel/type_environment.dart';

const String rayaValuePragmaName = 'raya:value';

const Code _rayaValueClassCode = Code('RayaValueClass');

/// Whether [cls] is annotated `@pragma('raya:value')`.
bool isRayaValueClass(Class cls, CoreTypes coreTypes) {
  for (final annotation in cls.annotations) {
    if (annotation is! ConstantExpression) continue;
    final constant = annotation.constant;
    if (constant is! InstanceConstant ||
        constant.classNode != coreTypes.pragmaClass) {
      continue;
    }
    final name = constant.fieldValues[coreTypes.pragmaName.fieldReference];
    if (name is StringConstant && name.value == rayaValuePragmaName) return true;
  }
  return false;
}

void transformLibraries(
  List<Library> libraries,
  CoreTypes coreTypes,
  ClassHierarchy hierarchy,
  DiagnosticReporter diagnosticReporter,
) {
  final transformer = _RayaValueTransformer(
    coreTypes,
    hierarchy,
    diagnosticReporter,
  );
  final changed = <Class>[];
  for (final library in libraries) {
    for (final cls in library.classes) {
      if (isRayaValueClass(cls, coreTypes) && transformer.checkAndComplete(cls)) {
        changed.add(cls);
      }
    }
  }
  if (changed.isNotEmpty) hierarchy.applyMemberChanges(changed);
  for (final library in libraries) {
    // Value classes are user code; `dart:` libraries don't compare them.
    if (library.importUri.isScheme('raya')) continue;
    transformer.visitLibrary(library);
  }
}

class _RayaValueTransformer extends Transformer {
  final CoreTypes coreTypes;
  final ClassHierarchy hierarchy;
  final DiagnosticReporter diagnosticReporter;
  final TypeEnvironment typeEnvironment;
  final Map<Class, bool> _isValue = {};
  StaticTypeContext? _context;

  _RayaValueTransformer(this.coreTypes, this.hierarchy, this.diagnosticReporter)
    : typeEnvironment = TypeEnvironment(coreTypes, hierarchy);

  late final Procedure _identical = coreTypes.index.getTopLevelProcedure(
    'raya:core',
    'identical',
  );
  late final Procedure _objectHash = coreTypes.index.getProcedure(
    'raya:core',
    'Object',
    'hash',
  );
  late final Procedure _objectHashAll = coreTypes.index.getProcedure(
    'raya:core',
    'Object',
    'hashAll',
  );
  late final Procedure _objectHashCode = coreTypes.index.getProcedure(
    'raya:core',
    'Object',
    'get:hashCode',
  );
  late final Class _float32x4 = coreTypes.index.getClass(
    'raya:typed_data',
    'Float32x4',
  );
  late final Class _float64x2 = coreTypes.index.getClass(
    'raya:typed_data',
    'Float64x2',
  );
  late final Class _int32x4 = coreTypes.index.getClass(
    'raya:typed_data',
    'Int32x4',
  );

  bool _isValueClass(Class cls) =>
      _isValue[cls] ??= isRayaValueClass(cls, coreTypes);

  void _error(TreeNode node, int offset, Uri fileUri, String message) {
    diagnosticReporter.report(
      Message(
        _rayaValueClassCode,
        problemMessage: message,
        correctionMessage:
            "See RAYA_PATCHES.md (SP-002) for what a value class may hold.",
      ),
      offset,
      1,
      fileUri,
    );
  }

  bool _isAllowedFieldType(DartType type) {
    if (type is! InterfaceType) return false;
    final cls = type.classNode;
    return cls == coreTypes.intClass ||
        cls == coreTypes.doubleClass ||
        cls == coreTypes.numClass ||
        cls == coreTypes.boolClass ||
        cls == coreTypes.stringClass ||
        cls == _float32x4 ||
        cls == _float64x2 ||
        cls == _int32x4 ||
        _isValueClass(cls);
  }

  /// Reports what [cls] breaks, and adds `==` and `hashCode` when it declares
  /// neither. Returns whether members were added.
  bool checkAndComplete(Class cls) {
    final name = cls.name;
    var ok = true;
    void error(String message, [TreeNode? node, int? offset]) {
      ok = false;
      _error(node ?? cls, offset ?? cls.fileOffset, cls.fileUri, message);
    }

    if (!cls.isFinal || cls.isAbstract || cls.isMixinDeclaration) {
      error("The value class '$name' must be a 'final class'.");
    }
    if (cls.typeParameters.isNotEmpty) {
      error("The value class '$name' can't have type parameters.");
    }
    if (cls.superclass != coreTypes.objectClass || cls.mixedInType != null) {
      error("The value class '$name' can only extend Object.");
    }
    for (final other in cls.enclosingLibrary.classes) {
      if (other.superclass == cls) {
        error(
          "The value class '$name' can't be extended (by '${other.name}').",
          other,
          other.fileOffset,
        );
      }
    }
    final fields = <Field>[];
    for (final field in cls.fields) {
      if (field.isStatic) continue;
      fields.add(field);
      if (!field.isFinal || field.isLate) {
        error(
          "The field '${field.name.text}' of the value class '$name' must be "
          "'final' and not 'late'.",
          field,
          field.fileOffset,
        );
      } else if (field.type is InterfaceType &&
          _lanes((field.type as InterfaceType).classNode) != null &&
          field.type.nullability != Nullability.nonNullable) {
        error(
          "The field '${field.name.text}' of the value class '$name' can't "
          "be a nullable SIMD value.",
          field,
          field.fileOffset,
        );
      } else if (!_isAllowedFieldType(field.type)) {
        error(
          "The field '${field.name.text}' of the value class '$name' has the "
          "type '${field.type.toText(const AstTextStrategy())}'; a value class "
          "holds only int, double, num, bool, String, Float32x4, Float64x2, "
          "Int32x4 and other value classes.",
          field,
          field.fileOffset,
        );
      }
    }
    Procedure? declared(String member) {
      for (final p in cls.procedures) {
        if (p.name.text == member && !p.isStatic && !p.isAbstract) return p;
      }
      return null;
    }

    final eq = declared('==');
    final hash = declared('hashCode');
    if ((eq == null) != (hash == null)) {
      error(
        "The value class '$name' must declare both '==' and 'hashCode', or "
        "neither (then both are generated from its fields).",
        eq ?? hash,
        (eq ?? hash)!.fileOffset,
      );
    }
    if (!ok || eq != null) return false;
    cls.addProcedure(_generateEquals(cls, fields));
    cls.addProcedure(_generateHashCode(cls, fields));
    return true;
  }

  InstanceGet _get(Expression receiver, Field field) => InstanceGet(
    InstanceAccessKind.Instance,
    receiver,
    field.name,
    interfaceTarget: field,
    resultType: field.type,
  );

  /// The values that make up [field] of [receiver]: the field itself, or
  /// its lanes for `Float32x4`, `Float64x2` and `Int32x4` (whose own `==` and
  /// `hashCode` are identity).
  List<Expression> _components(Expression Function() receiver, Field field) {
    final type = field.type;
    if (type is InterfaceType) {
      final lanes = _lanes(type.classNode);
      if (lanes != null) {
        return [
          for (final lane in lanes)
            InstanceGet(
              InstanceAccessKind.Instance,
              _get(receiver(), field),
              lane.name,
              interfaceTarget: lane,
              resultType: lane.getterType,
            ),
        ];
      }
    }
    return [_get(receiver(), field)];
  }

  List<Procedure>? _lanes(Class cls) {
    List<Procedure> get(String c, List<String> names) => [
      for (final n in names)
        coreTypes.index.getProcedure('raya:typed_data', c, 'get:$n'),
    ];
    if (cls == _float32x4) return get('Float32x4', ['x', 'y', 'z', 'w']);
    if (cls == _float64x2) return get('Float64x2', ['x', 'y']);
    if (cls == _int32x4) return get('Int32x4', ['x', 'y', 'z', 'w']);
    return null;
  }

  /// `bool operator ==(Object other) => other is C && other.f == f && ...;`
  /// (lane by lane for SIMD fields).
  Procedure _generateEquals(Class cls, List<Field> fields) {
    final thisType = InterfaceType(cls, Nullability.nonNullable);
    final other = PositionalParameter(
      cosmeticName: 'other',
      type: coreTypes.objectNonNullableRawType,
    );
    Expression body = IsExpression(VariableGet(other), thisType);
    for (final field in fields) {
      final left = _components(() => VariableGet(other, thisType), field);
      final right = _components(() => ThisExpression(), field);
      for (var i = 0; i < left.length; i++) {
        final staticType = left.length == 1
            ? field.type
            : (left[i] as InstanceGet).resultType;
        final fieldEquals = _equalsTarget(staticType);
        body = LogicalExpression(
          body,
          LogicalExpressionOperator.AND,
          EqualsCall(
            left[i],
            right[i],
            functionType: fieldEquals.getterType as FunctionType,
            interfaceTarget: fieldEquals,
          ),
        );
      }
    }
    return Procedure(
      Name('=='),
      ProcedureKind.Operator,
      FunctionNode(
        ReturnStatement(body),
        positionalParameters: [other],
        returnType: coreTypes.boolNonNullableRawType,
      ),
      isSynthetic: true,
      fileUri: cls.fileUri,
    )..fileOffset = cls.fileOffset;
  }

  Procedure _equalsTarget(DartType type) {
    final cls = type is InterfaceType ? type.classNode : coreTypes.objectClass;
    final target = hierarchy.getInterfaceMember(cls, Name('=='));
    return (target as Procedure?) ?? coreTypes.objectEquals;
  }

  /// `int get hashCode => Object.hash(f, ...);` (lanes for SIMD fields;
  /// `f.hashCode` for one value, `Object.hashAll([...])` for more than 20,
  /// `0` for none).
  Procedure _generateHashCode(Class cls, List<Field> fields) {
    final values = [
      for (final f in fields) ..._components(() => ThisExpression(), f),
    ];
    final Expression body;
    if (values.isEmpty) {
      body = IntLiteral(0);
    } else if (values.length == 1) {
      body = InstanceGet(
        InstanceAccessKind.Instance,
        values.single,
        Name('hashCode'),
        interfaceTarget: _objectHashCode,
        resultType: coreTypes.intNonNullableRawType,
      );
    } else if (values.length <= 20) {
      body = StaticInvocation(_objectHash, Arguments(values));
    } else {
      body = StaticInvocation(
        _objectHashAll,
        Arguments([
          ListLiteral(values, typeArgument: coreTypes.objectNullableRawType),
        ]),
      );
    }
    return Procedure(
      Name('hashCode'),
      ProcedureKind.Getter,
      FunctionNode(
        ReturnStatement(body),
        returnType: coreTypes.intNonNullableRawType,
      ),
      isSynthetic: true,
      fileUri: cls.fileUri,
    )..fileOffset = cls.fileOffset;
  }

  // identical(a, b) on values -> a == b.

  @override
  TreeNode defaultMember(Member node) {
    _context = StaticTypeContext(node, typeEnvironment);
    final result = super.defaultMember(node);
    _context = null;
    return result;
  }

  Class? _valueClassOf(Expression e) {
    final context = _context;
    if (context == null) return null;
    final type = e.getStaticType(context);
    if (type is InterfaceType &&
        type.nullability == Nullability.nonNullable &&
        _isValueClass(type.classNode)) {
      return type.classNode;
    }
    return null;
  }

  @override
  TreeNode visitStaticInvocation(StaticInvocation node) {
    node.transformChildren(this);
    if (node.target != _identical) return node;
    final args = node.arguments.positional;
    if (args.length != 2) return node;
    final a = args[0], b = args[1];
    final aClass = _valueClassOf(a);
    if (aClass != null) {
      final target = _equalsTarget(InterfaceType(aClass, Nullability.nonNullable));
      return EqualsCall(
        a,
        b,
        functionType: target.getterType as FunctionType,
        interfaceTarget: target,
      )..fileOffset = node.fileOffset;
    }
    final bClass = _valueClassOf(b);
    if (bClass != null) {
      // Evaluate `a` first: let t = a in b == t.
      final target = _equalsTarget(InterfaceType(bClass, Nullability.nonNullable));
      final tmp = SyntheticVariable(
        initializer: a,
        type: a.getStaticType(_context!),
      );
      return Let(
        tmp,
        EqualsCall(
          b,
          VariableGet(tmp),
          functionType: target.getterType as FunctionType,
          interfaceTarget: target,
        )..fileOffset = node.fileOffset,
      );
    }
    return node;
  }

}
