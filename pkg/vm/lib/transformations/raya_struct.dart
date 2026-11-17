// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

/// Raya (SP-005): inline struct layout for `@pragma('raya:value')` classes.
///
/// **Inline fields.** An instance field of value-class type `C` in an ordinary
/// class is replaced by one field per scalar slot of `C` (nested value classes
/// flattened), and a getter/setter pair that takes over the field's
/// references; see [_RayaStructTransformer.flattenFields]. With the value pass
/// (SP-002) `k.f = k.f + v` then loads and stores unboxed slots and allocates
/// nothing. Classes with a `const` constructor (their instances may be
/// constants), mixins, enums and annotated fields are left alone.
///
/// **Arrays of structs.** A `StructList<C>` (any class annotated `@pragma('raya:struct-list')`, see
/// `runtime/tests/vm/dart/raya_struct_list_lib.dart`) whose element type `C` is
/// a value class known at the call site is built as a generated subclass of
/// the library's `@pragma('raya:struct-list-bytes')` class, which stores every
/// element's fields inline in one `Uint8List`, in C layout:
///
///  * fields in declaration order, each at its natural alignment; a nested
///    value class is laid out inline the same way (a C struct member);
///  * `double` is 8 bytes (`float64`), or 4 (`float32`) with
///    `@pragma('raya:f32')` on the field; `int` is 8 (`int64`); `bool` is 1
///    (`uint8`, 0 or 1); `Float32x4` is 16, aligned to 16;
///  * the element size is rounded up to the largest alignment.
///
/// `operator []` checks the index once and builds the element from its
/// fields through a generated constructor (`C._sc$fields`), so with the value
/// pass (SP-002) a read in a loop allocates nothing; `operator []=` stores the
/// fields. `StructList.sizeOf<C>()` becomes the element size.
///
/// A value class qualifies when it is annotated `@pragma('raya:value')`, is not
/// abstract or generic, extends `Object`, and has only final instance fields
/// without initializers, of the types above. Other element types, generic call
/// sites and JIT builds keep the library's object-backed list.
library vm.transformations.raya_struct;

import 'package:kernel/ast.dart';
import 'package:kernel/clone.dart' show CloneVisitorNotMembers;
import 'package:kernel/core_types.dart' show CoreTypes;

const kRayaValuePragmaName = 'raya:value';
const kRayaF32PragmaName = 'raya:f32';
const kRayaStructListPragmaName = 'raya:struct-list';
const kRayaStructListBytesPragmaName = 'raya:struct-list-bytes';

void transformComponent(Component component, CoreTypes coreTypes) {
  Class? listClass, bytesClass;
  for (final library in component.libraries) {
    for (final cls in library.classes) {
      if (_hasPragma(coreTypes, cls.annotations, kRayaStructListPragmaName)) {
        listClass = cls;
        for (final other in library.classes) {
          if (_hasPragma(coreTypes, other.annotations, kRayaStructListBytesPragmaName)) {
            bytesClass = other;
          }
        }
      }
    }
  }
  final api = listClass != null && bytesClass != null ? _StructListApi.find(listClass, bytesClass) : null;
  final transformer = _RayaStructTransformer(coreTypes, api);
  transformer.flattenFields(component);
  if (api != null) {
    for (final library in component.libraries) {
      library.transformChildren(transformer);
    }
  }
  for (final apply in transformer._pending) {
    apply();
  }
}

bool _hasPragma(CoreTypes coreTypes, List<Expression> annotations, String name) {
  for (final annotation in annotations) {
    if (annotation is! ConstantExpression) continue;
    final constant = annotation.constant;
    if (constant is! InstanceConstant || constant.classNode != coreTypes.pragmaClass) continue;
    final value = constant.fieldValues[coreTypes.pragmaName.fieldReference];
    if (value is StringConstant && value.value == name) return true;
  }
  return false;
}

/// The members of the struct-list library the generated code uses.
class _StructListApi {
  final Class listClass, bytesClass;
  final Procedure filled, fromBytes, sizeOf, alloc, check, fill;
  final Constructor bytesConstructor;
  final Map<String, Procedure> accessors;

  _StructListApi(this.listClass, this.bytesClass, this.filled, this.fromBytes, this.sizeOf, this.alloc, this.check,
      this.fill, this.bytesConstructor, this.accessors);

  static _StructListApi? find(Class listClass, Class bytesClass) {
    Procedure? proc(Class c, String name) {
      for (final p in c.procedures) {
        if (p.name.text == name) return p;
      }
      return null;
    }

    final filled = proc(listClass, 'filled'), fromBytes = proc(listClass, 'fromBytes');
    final sizeOf = proc(listClass, 'sizeOf'), alloc = proc(bytesClass, '_alloc');
    final check = proc(bytesClass, '_check'), fill = proc(bytesClass, '_fill');
    final ctors = bytesClass.constructors.where((c) => c.name.text == '_').toList();
    final accessors = <String, Procedure>{};
    for (final kind in _Kind.values) {
      for (final prefix in ['_get', '_set']) {
        final p = proc(bytesClass, '$prefix${kind.suffix}');
        if (p == null) return null;
        accessors['$prefix${kind.suffix}'] = p;
      }
    }
    if (filled == null || fromBytes == null || sizeOf == null || alloc == null || check == null || fill == null) {
      return null;
    }
    if (ctors.length != 1) return null;
    return _StructListApi(listClass, bytesClass, filled, fromBytes, sizeOf, alloc, check, fill, ctors.single, accessors);
  }
}

enum _Kind {
  f32('F32', 4),
  f64('F64', 8),
  i64('I64', 8),
  boolean('Bool', 1),
  f32x4('F32x4', 16);

  final String suffix;
  final int size;
  const _Kind(this.suffix, this.size);
}

/// One scalar slot of the flattened layout: the field path from the element
/// to the slot, its kind and byte offset.
class _Leaf {
  final List<Field> path;
  final _Kind kind;
  final int offset;
  _Leaf(this.path, this.kind, this.offset);
}

/// The layout of a value class: its fields (in order) and, per field, either a
/// scalar kind or a nested layout.
class _Layout {
  final Class cls;
  final List<Field> fields;
  final List<Object> members; // _Kind or _Layout, parallel to fields
  final List<int> offsets; // byte offset of each field within the class
  final int size, align;
  Constructor? fieldsConstructor;
  Class? listClass;
  Constructor? listConstructor;

  _Layout(this.cls, this.fields, this.members, this.offsets, this.size, this.align);

  void leaves(List<Field> prefix, int base, List<_Leaf> out) {
    for (var i = 0; i < fields.length; i++) {
      final path = [...prefix, fields[i]];
      final m = members[i];
      if (m is _Kind) {
        out.add(_Leaf(path, m, base + offsets[i]));
      } else {
        (m as _Layout).leaves(path, base + offsets[i], out);
      }
    }
  }
}

class _RayaStructTransformer extends Transformer {
  final CoreTypes coreTypes;
  final _StructListApi? _api;
  _StructListApi get api => _api!;
  final Map<Class, _Layout?> _layouts = {};
  // Classes and constructors are added after the traversal, which iterates
  // the libraries' class and member lists.
  final List<void Function()> _pending = [];

  _RayaStructTransformer(this.coreTypes, this._api);

  /// Inline fields: an instance field `C f` (C a value class) of an ordinary
  /// class K becomes one field per scalar slot of C (`_sc$f$x`, ...), and `f`
  /// becomes a getter that builds a C from them (and, for a non-final field, a
  /// setter that stores them). The getter and setter take over the field's
  /// references, so every `k.f` and `k.f = v` in the program uses them; field
  /// initializers and constructor initializers of `f` initialize the slots.
  void flattenFields(Component component) {
    for (final library in component.libraries) {
      if (library.importUri.isScheme('dart')) continue;
      for (final cls in library.classes) {
        if (_hasPragma(coreTypes, cls.annotations, kRayaValuePragmaName)) continue;
        if (cls.isMixinDeclaration || cls.isMixinApplication || cls.isAnonymousMixin || cls.isEnum) continue;
        if (cls.constructors.any((c) => c.isConst)) continue;
        for (final field in [...cls.fields]) {
          _flattenField(cls, field);
        }
      }
    }
  }

  void _flattenField(Class cls, Field field) {
    if (field.isStatic || field.isLate || field.isCovariantByDeclaration || field.annotations.isNotEmpty) return;
    final type = field.type;
    if (type is! InterfaceType || type.nullability != Nullability.nonNullable) return;
    final layout = _layoutOf(type.classNode);
    if (layout == null) return;
    // Every generative constructor must initialize the field directly, in its
    // initializer list or through the field's initializer.
    final ctors = <Constructor, int>{}; // constructor -> index of its FieldInitializer, or -1
    for (final ctor in cls.constructors) {
      if (ctor.isExternal) return;
      if (ctor.initializers.any((i) => i is RedirectingInitializer)) continue;
      final index = ctor.initializers.indexWhere((i) => i is FieldInitializer && i.field == field);
      if (index < 0 && field.initializer == null) return;
      ctors[ctor] = index;
    }

    final leaves = <_Leaf>[];
    layout.leaves(const [], 0, leaves);
    final slots = <Field>[];
    for (final leaf in leaves) {
      final name = Name('_sc\$${field.name.text}\$${leaf.path.map((f) => f.name.text).join('\$')}', cls.enclosingLibrary);
      final slotType = leaf.path.last.type;
      final slot = field.isFinal
          ? Field.immutable(name, type: slotType, isFinal: true, fileUri: field.fileUri)
          : Field.mutable(name, type: slotType, fileUri: field.fileUri);
      slot.fileOffset = field.fileOffset;
      slots.add(slot);
    }

    Expression read(Expression Function() base, _Leaf leaf) {
      var e = base();
      for (final f in leaf.path) {
        e = InstanceGet(InstanceAccessKind.Instance, e, f.name, interfaceTarget: f, resultType: f.type);
      }
      return e;
    }

    List<Initializer> initializersFrom(Expression value) {
      final v = SyntheticVariable(initializer: value, type: type, isFinal: true);
      return [
        LocalInitializer(v),
        for (var i = 0; i < leaves.length; i++) FieldInitializer(slots[i], read(() => VariableGet(v), leaves[i])),
      ];
    }

    ctors.forEach((ctor, index) {
      if (index >= 0) {
        final init = ctor.initializers[index] as FieldInitializer;
        final replacement = initializersFrom(init.value);
        ctor.initializers.replaceRange(index, index + 1, replacement);
        setParents(replacement, ctor);
      } else {
        final replacement = initializersFrom(CloneVisitorNotMembers().clone(field.initializer!));
        ctor.initializers.insertAll(0, replacement);
        setParents(replacement, ctor);
      }
    });

    Expression build(_Layout l, int Function() next) {
      final args = <Expression>[];
      for (var i = 0; i < l.fields.length; i++) {
        final m = l.members[i];
        if (m is _Kind) {
          final slot = slots[next()];
          args.add(InstanceGet(InstanceAccessKind.Instance, ThisExpression(), slot.name,
              interfaceTarget: slot, resultType: slot.type));
        } else {
          args.add(build(m as _Layout, next));
        }
      }
      return ConstructorInvocation(_fieldsConstructor(l), Arguments(args));
    }

    var slotIndex = 0;
    final getter = Procedure(
      field.name,
      ProcedureKind.Getter,
      FunctionNode(ReturnStatement(build(layout, () => slotIndex++)), returnType: type),
      fileUri: field.fileUri,
      reference: field.getterReference,
    )..fileOffset = field.fileOffset;
    getter.addAnnotation(ConstantExpression(_pragma('vm:prefer-inline')));

    Procedure? setter;
    if (!field.isFinal) {
      final value = PositionalParameter(cosmeticName: 'value', type: type, isSynthesized: true);
      setter = Procedure(
        field.name,
        ProcedureKind.Setter,
        FunctionNode(
          Block([
            for (var i = 0; i < leaves.length; i++)
              ExpressionStatement(InstanceSet(InstanceAccessKind.Instance, ThisExpression(), slots[i].name,
                  read(() => VariableGet(value), leaves[i]),
                  interfaceTarget: slots[i])),
          ]),
          positionalParameters: [value],
          returnType: const VoidType(),
        ),
        fileUri: field.fileUri,
        reference: field.setterReference,
      )..fileOffset = field.fileOffset;
      setter.addAnnotation(ConstantExpression(_pragma('vm:prefer-inline')));
    }

    cls.fields.remove(field);
    for (final slot in slots) {
      cls.addField(slot);
    }
    cls.addProcedure(getter);
    if (setter != null) cls.addProcedure(setter);
  }

  _Layout? _layoutOf(Class cls) {
    if (_layouts.containsKey(cls)) return _layouts[cls];
    _layouts[cls] = null; // guards recursion
    final layout = _computeLayout(cls);
    _layouts[cls] = layout;
    return layout;
  }

  _Layout? _computeLayout(Class cls) {
    if (!_hasPragma(coreTypes, cls.annotations, kRayaValuePragmaName)) return null;
    if (cls.isAbstract || cls.typeParameters.isNotEmpty || cls.superclass != coreTypes.objectClass) return null;
    if (cls.mixedInType != null) return null;
    final fields = <Field>[], members = <Object>[], offsets = <int>[];
    var size = 0, align = 1;
    for (final field in cls.fields) {
      if (field.isStatic) continue;
      if (!field.isFinal || field.isLate || field.initializer != null) return null;
      final type = field.type;
      if (type is! InterfaceType || type.nullability != Nullability.nonNullable) return null;
      Object member;
      int fieldSize, fieldAlign;
      final c = type.classNode;
      if (c == coreTypes.doubleClass) {
        member = _hasPragma(coreTypes, field.annotations, kRayaF32PragmaName) ? _Kind.f32 : _Kind.f64;
      } else if (c == coreTypes.intClass) {
        member = _Kind.i64;
      } else if (c == coreTypes.boolClass) {
        member = _Kind.boolean;
      } else if (c.name == 'Float32x4' && c.enclosingLibrary.importUri.toString() == 'dart:typed_data') {
        member = _Kind.f32x4;
      } else {
        final nested = _layoutOf(c);
        if (nested == null) return null;
        member = nested;
      }
      if (member is _Kind) {
        fieldSize = member.size;
        fieldAlign = member.size;
      } else {
        fieldSize = (member as _Layout).size;
        fieldAlign = member.align;
      }
      size = (size + fieldAlign - 1) & -fieldAlign;
      fields.add(field);
      members.add(member);
      offsets.add(size);
      size += fieldSize;
      if (fieldAlign > align) align = fieldAlign;
    }
    if (fields.isEmpty) return null;
    size = (size + align - 1) & -align;
    return _Layout(cls, fields, members, offsets, size, align);
  }

  /// `C._sc$fields(f0, f1, ...)`: sets the fields, runs nothing else.
  Constructor _fieldsConstructor(_Layout layout) {
    final existing = layout.fieldsConstructor;
    if (existing != null) return existing;
    final cls = layout.cls;
    final params = [
      for (final f in layout.fields) PositionalParameter(cosmeticName: f.name.text, type: f.type, isSynthesized: true),
    ];
    final objectConstructor = coreTypes.objectClass.constructors.single;
    final ctor = Constructor(
      FunctionNode(EmptyStatement(), positionalParameters: params, returnType: const VoidType()),
      name: Name(r'_sc$fields', cls.enclosingLibrary),
      isSynthetic: true,
      fileUri: cls.fileUri,
      initializers: [
        for (var i = 0; i < params.length; i++) FieldInitializer(layout.fields[i], VariableGet(params[i])),
        SuperInitializer(objectConstructor, Arguments.empty()),
      ],
    )..fileOffset = cls.fileOffset;
    _pending.add(() => cls.addConstructor(ctor));
    layout.fieldsConstructor = ctor;
    return ctor;
  }

  InstanceConstant _pragma(String name) => InstanceConstant(coreTypes.pragmaClass.reference, const [], {
        coreTypes.pragmaName.fieldReference: StringConstant(name),
        coreTypes.pragmaOptions.fieldReference: NullConstant(),
      });

  Expression _call(Expression receiver, Procedure target, List<Expression> args, {FunctionType? functionType}) =>
      InstanceInvocation(InstanceAccessKind.Instance, receiver, target.name, Arguments(args),
          interfaceTarget: target, functionType: functionType ?? target.getterType as FunctionType);

  /// The generated list class for [layout]'s class, in that class's library.
  void _ensureListClass(_Layout layout) {
    if (layout.listClass != null) return;
    final cls = layout.cls;
    final library = cls.enclosingLibrary;
    final elementType = InterfaceType(cls, Nullability.nonNullable);
    final listCls = Class(
      name: '_RayaStructList\$${cls.name}',
      supertype: Supertype(api.bytesClass, [elementType]),
      fileUri: cls.fileUri,
    )
      ..fileOffset = cls.fileOffset
      ..isFinal = true;
    _pending.add(() => library.addClass(listCls));

    final bytesParam = PositionalParameter(
        cosmeticName: 'bytes', type: api.bytesConstructor.function.positionalParameters[0].type, isSynthesized: true);
    final ctor = Constructor(
      FunctionNode(EmptyStatement(), positionalParameters: [bytesParam], returnType: const VoidType()),
      name: Name(''),
      isSynthetic: true,
      fileUri: cls.fileUri,
      initializers: [
        SuperInitializer(
            api.bytesConstructor,
            Arguments([VariableGet(bytesParam), IntLiteral(layout.size), IntLiteral(layout.align)])),
      ],
    )..fileOffset = cls.fileOffset;
    listCls.addConstructor(ctor);

    final leaves = <_Leaf>[];
    layout.leaves(const [], 0, leaves);

    // operator [](int index) => C._sc$fields(...)
    final getIndex = PositionalParameter(cosmeticName: 'index', type: coreTypes.intNonNullableRawType, isSynthesized: true);
    Expression build(_Layout l, int base) {
      final args = <Expression>[];
      for (var i = 0; i < l.fields.length; i++) {
        final m = l.members[i];
        final offset = base + l.offsets[i];
        if (m is _Kind) {
          args.add(_call(ThisExpression(), api.accessors['_get${m.suffix}']!, [
            VariableGet(getIndex),
            IntLiteral(layout.size ~/ m.size),
            IntLiteral(offset ~/ m.size),
          ]));
        } else {
          args.add(build(m as _Layout, offset));
        }
      }
      return ConstructorInvocation(_fieldsConstructor(l), Arguments(args));
    }

    final checkType = FunctionType([coreTypes.intNonNullableRawType], const VoidType(), Nullability.nonNullable);
    final getter = Procedure(
      Name('[]'),
      ProcedureKind.Operator,
      FunctionNode(
        Block([
          ExpressionStatement(_call(ThisExpression(), api.check, [VariableGet(getIndex)], functionType: checkType)),
          ReturnStatement(build(layout, 0)),
        ]),
        positionalParameters: [getIndex],
        returnType: elementType,
      ),
      fileUri: cls.fileUri,
    )..fileOffset = cls.fileOffset;
    getter.addAnnotation(ConstantExpression(_pragma('vm:prefer-inline')));
    listCls.addProcedure(getter);

    // operator []=(int index, C value) { ...stores... }
    final setIndex = PositionalParameter(cosmeticName: 'index', type: coreTypes.intNonNullableRawType, isSynthesized: true);
    final value =
        PositionalParameter(cosmeticName: 'value', type: elementType, isSynthesized: true, isCovariantByClass: true);
    final stores = <Statement>[
      ExpressionStatement(_call(ThisExpression(), api.check, [VariableGet(setIndex)], functionType: checkType)),
    ];
    for (final leaf in leaves) {
      Expression read = VariableGet(value);
      for (final f in leaf.path) {
        read = InstanceGet(InstanceAccessKind.Instance, read, f.name, interfaceTarget: f, resultType: f.type);
      }
      stores.add(ExpressionStatement(_call(ThisExpression(), api.accessors['_set${leaf.kind.suffix}']!, [
        VariableGet(setIndex),
        IntLiteral(layout.size ~/ leaf.kind.size),
        IntLiteral(leaf.offset ~/ leaf.kind.size),
        read,
      ])));
    }
    final setter = Procedure(
      Name('[]='),
      ProcedureKind.Operator,
      FunctionNode(Block(stores), positionalParameters: [setIndex, value], returnType: const VoidType()),
      fileUri: cls.fileUri,
    )..fileOffset = cls.fileOffset;
    setter.addAnnotation(ConstantExpression(_pragma('vm:prefer-inline')));
    listCls.addProcedure(setter);

    layout.listClass = listCls;
    layout.listConstructor = ctor;
  }

  @override
  TreeNode visitStaticInvocation(StaticInvocation node) {
    node.transformChildren(this);
    final target = node.target;
    if (target != api.filled && target != api.fromBytes && target != api.sizeOf) return node;
    final types = node.arguments.types;
    if (types.length != 1) return node;
    final type = types.single;
    if (type is! InterfaceType || type.nullability != Nullability.nonNullable) return node;
    final layout = _layoutOf(type.classNode);
    if (layout == null) return node;
    if (target == api.sizeOf) {
      return IntLiteral(layout.size)..fileOffset = node.fileOffset;
    }
    _ensureListClass(layout);
    final listType = InterfaceType(layout.listClass!, Nullability.nonNullable);
    final args = node.arguments.positional;
    if (target == api.fromBytes) {
      return ConstructorInvocation(layout.listConstructor!, Arguments([args[0]]))..fileOffset = node.fileOffset;
    }
    // filled(n, fill): let n = .., fill = .., l = new _RayaStructList$C(_alloc(n, size)) in { l._fill(fill); } l
    final lengthVar = SyntheticVariable(initializer: args[0], type: coreTypes.intNonNullableRawType, isFinal: true);
    final fillVar = SyntheticVariable(initializer: args[1], type: type, isFinal: true);
    final listVar = SyntheticVariable(
        initializer: ConstructorInvocation(layout.listConstructor!,
            Arguments([StaticInvocation(api.alloc, Arguments([VariableGet(lengthVar), IntLiteral(layout.size)]))])),
        type: listType,
        isFinal: true);
    final fillType = FunctionType([type], const VoidType(), Nullability.nonNullable);
    return Let(
        lengthVar,
        Let(
            fillVar,
            Let(
                listVar,
                BlockExpression(
                    Block([
                      ExpressionStatement(
                          _call(VariableGet(listVar), api.fill, [VariableGet(fillVar)], functionType: fillType)),
                    ]),
                    VariableGet(listVar)))))
      ..fileOffset = node.fileOffset;
  }
}
