// Copyright (c) 2026, SplitClub. Raya (SP-007): allocation-free loops.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.
//
// Loops over typed lists: `for (x in l)` and `l.forEach(f)`,
// where `l`'s static type is a typed-data list (`Float64List`, `Int32List`,
// `Float32x4List`, ...), become an indexed loop: `final #l = l, #n =
// #l.length; for (var #i = 0; #i < #n; #i++) { x = #l[#i]; ... }` (and
// `#f(#l[#i])` with `final #f = f`). Typed lists are SDK-only final classes of
// fixed length whose iterator and forEach read `length` once and index from
// 0, so the program is the same; but there is no iterator object and no
// dynamic `[]` returning a boxed element, and the VM can inline the closure.
// Skipped when closure context lowering is on (the upstream for-in lowering
// then keeps them).

import 'package:kernel/ast.dart';
import 'package:kernel/class_hierarchy.dart';
import 'package:kernel/core_types.dart';
import 'package:kernel/type_environment.dart';

void transformLibraries(
  List<Library> libraries,
  CoreTypes coreTypes,
  ClassHierarchy hierarchy,
) {
  final transformer = _RayaLoopsTransformer(coreTypes, hierarchy);
  for (final library in libraries) {
    // User code only; the SDK's own loops are written by hand.
    if (library.importUri.isScheme('raya')) continue;
    transformer.visitLibrary(library);
  }
}

class _RayaLoopsTransformer extends Transformer {
  final CoreTypes coreTypes;
  final ClassHierarchy hierarchy;
  final TypeEnvironment typeEnvironment;
  StaticTypeContext? _context;

  _RayaLoopsTransformer(this.coreTypes, this.hierarchy)
    : typeEnvironment = TypeEnvironment(coreTypes, hierarchy);

  @override
  TreeNode defaultMember(Member node) {
    _context = StaticTypeContext(node, typeEnvironment);
    final result = super.defaultMember(node);
    _context = null;
    return result;
  }

  // Loops over typed lists -> indexed loops.

  static const _typedLists = {
    'Int8List', 'Uint8List', 'Uint8ClampedList', 'Int16List', 'Uint16List', //
    'Int32List', 'Uint32List', 'Int64List', 'Uint64List', 'Float32List',
    'Float64List', 'Float32x4List', 'Int32x4List', 'Float64x2List',
  };

  late final Set<Class> _typedListClasses = {
    for (final name in _typedLists)
      coreTypes.index.getClass('raya:typed_data', name),
  };

  late final Procedure _intLess =
      hierarchy.getInterfaceMember(coreTypes.intClass, Name('<')) as Procedure;
  late final Procedure _intPlus =
      hierarchy.getInterfaceMember(coreTypes.intClass, Name('+')) as Procedure;

  /// The typed-list class of [e]'s static type, or null.
  Class? _typedListOf(Expression e) {
    final context = _context;
    if (context == null) return null;
    final type = e.getStaticType(context);
    if (type is InterfaceType &&
        type.nullability == Nullability.nonNullable &&
        _typedListClasses.contains(type.classNode)) {
      return type.classNode;
    }
    return null;
  }

  /// `{ final #l = list, #n = #l.length; for (var #i = 0; #i < #n; #i++) {
  /// body(#l[#i]) } }`.
  Statement _indexedLoop(
    Class cls,
    Expression list,
    List<Statement> before,
    List<Statement> Function(Expression element) body,
    int fileOffset,
  ) {
    final listType = InterfaceType(cls, Nullability.nonNullable);
    final lengthGetter = hierarchy.getInterfaceMember(cls, Name('length'))!;
    final index = hierarchy.getInterfaceMember(cls, Name('[]')) as Procedure;
    final intType = coreTypes.intNonNullableRawType;
    // `E` of `List<E>` for this typed list (`double` for Float64List).
    final elementType = hierarchy
        .getInterfaceTypeArgumentsAsInstanceOfClass(listType, coreTypes.listClass)!
        .single;
    final l = SyntheticVariable(
      cosmeticName: ':raya-list',
      initializer: list,
      type: listType,
      isFinal: true,
    )..fileOffset = fileOffset;
    final n = SyntheticVariable(
      cosmeticName: ':raya-length',
      initializer: InstanceGet(
        InstanceAccessKind.Instance,
        VariableGet(l),
        Name('length'),
        interfaceTarget: lengthGetter,
        resultType: intType,
      ),
      type: intType,
      isFinal: true,
    )..fileOffset = fileOffset;
    final i = SyntheticVariable(
      cosmeticName: ':raya-index',
      initializer: IntLiteral(0),
      type: intType,
    )..fileOffset = fileOffset;
    final element = InstanceInvocation(
      InstanceAccessKind.Instance,
      VariableGet(l),
      Name('[]'),
      Arguments([VariableGet(i)]),
      interfaceTarget: index,
      functionType: FunctionType(
        [intType],
        elementType,
        Nullability.nonNullable,
      ),
    )..fileOffset = fileOffset;
    final loop = ForStatement(
      [VariableDeclaration(i)..fileOffset = fileOffset],
      InstanceInvocation(
        InstanceAccessKind.Instance,
        VariableGet(i),
        Name('<'),
        Arguments([VariableGet(n)]),
        interfaceTarget: _intLess,
        functionType: _intLess.getterType as FunctionType,
      ),
      [
        VariableSet(
          i,
          InstanceInvocation(
            InstanceAccessKind.Instance,
            VariableGet(i),
            Name('+'),
            Arguments([IntLiteral(1)]),
            interfaceTarget: _intPlus,
            functionType: FunctionType(
              [intType],
              intType,
              Nullability.nonNullable,
            ),
          ),
        ),
      ],
      Block(body(element)),
    )..fileOffset = fileOffset;
    VariableStatement declare(SyntheticVariable v) =>
        VariableStatement(VariableDeclaration(v)..fileOffset = fileOffset)
          ..fileOffset = fileOffset;
    return Block([declare(l), ...before, declare(n), loop])
      ..fileOffset = fileOffset;
  }

  @override
  TreeNode visitForInStatement(ForInStatement node) {
    node.transformChildren(this);
    if (node.isAsync) return node;
    final cls = _typedListOf(node.iterable);
    if (cls == null) return node;
    final variable = node.variable;
    return _indexedLoop(cls, node.iterable, const [], (element) {
      element.parent = variable;
      variable.initializer = element;
      return [
        VariableStatement(
          VariableDeclaration(variable)..fileOffset = variable.fileOffset,
        )..fileOffset = variable.fileOffset,
        node.body,
      ];
    }, node.fileOffset);
  }

  @override
  TreeNode visitExpressionStatement(ExpressionStatement node) {
    node.transformChildren(this);
    final call = node.expression;
    if (call is! InstanceInvocation ||
        call.name.text != 'forEach' ||
        call.arguments.positional.length != 1 ||
        call.arguments.named.isNotEmpty ||
        call.arguments.types.isNotEmpty) {
      return node;
    }
    final cls = _typedListOf(call.receiver);
    if (cls == null) return node;
    final action = call.arguments.positional.single;
    final actionType = action.getStaticType(_context!);
    if (actionType is! FunctionType ||
        actionType.nullability != Nullability.nonNullable ||
        actionType.typeParameters.isNotEmpty ||
        actionType.requiredParameterCount > 1 ||
        actionType.positionalParameters.isEmpty) {
      return node;
    }
    final f = SyntheticVariable(
      cosmeticName: ':raya-action',
      initializer: action,
      type: actionType,
      isFinal: true,
    )..fileOffset = node.fileOffset;
    return _indexedLoop(
      cls,
      call.receiver,
      [
        VariableStatement(VariableDeclaration(f)..fileOffset = node.fileOffset)
          ..fileOffset = node.fileOffset,
      ],
      (element) => [
        ExpressionStatement(
          FunctionInvocation(
            FunctionAccessKind.FunctionType,
            VariableGet(f),
            Arguments([element]),
            functionType: actionType,
          )..fileOffset = node.fileOffset,
        ),
      ],
      node.fileOffset,
    );
  }
}
