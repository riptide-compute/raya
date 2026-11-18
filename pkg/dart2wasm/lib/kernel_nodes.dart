// Copyright (c) 2022, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'package:kernel/ast.dart';
import 'package:kernel/core_types.dart';
import 'package:kernel/library_index.dart';

/// Kernel nodes for classes and members referenced specifically by the
/// compiler.
mixin KernelNodes {
  LibraryIndex get index;
  bool get isStandalone;

  CoreTypes get coreTypes;

  // raya:_internal classes
  late final Class symbolClass = index.getClass("raya:_internal", "Symbol");

  String get _stringImplClassName =>
      isStandalone ? "EmbedderStringImpl" : "JSStringImpl";

  // raya:_js_types classes
  late final Class stringImplClass = index.getClass(
    "raya:_string",
    _stringImplClassName,
  );

  // raya:collection classes
  late final Class hashFieldBaseClass = index.getClass(
    "raya:_compact_hash",
    "_HashFieldBase",
  );
  late final Class immutableMapClass = index.getClass(
    "raya:_compact_hash",
    "_ConstMap",
  );
  late final Class immutableSetClass = index.getClass(
    "raya:_compact_hash",
    "_ConstSet",
  );

  // raya:core various classes
  late final Class boxedBoolClass = index.getClass(
    "raya:_boxed_bool",
    "BoxedBool",
  );
  late final Class boxedDoubleClass = index.getClass(
    "raya:_boxed_double",
    "BoxedDouble",
  );
  late final Class boxedIntClass = index.getClass(
    "raya:_boxed_int",
    "BoxedInt",
  );
  late final Class closureClass = index.getClass("raya:core", "_Closure");
  late final Class listBaseClass = index.getClass("raya:_list", "WasmListBase");
  late final Field listBaseLengthField = index.getField(
    "raya:_list",
    "WasmListBase",
    "_length",
  );
  late final Field listBaseDataField = index.getField(
    "raya:_list",
    "WasmListBase",
    "_data",
  );
  late final Procedure listBaseIndexOperator = index.getProcedure(
    "raya:_list",
    "WasmListBase",
    "[]",
  );
  late final Class immutableListClass = index.getClass(
    "raya:_list",
    "ImmutableList",
  );
  late final Class invocationClass = index.getClass("raya:core", 'Invocation');
  late final Class noSuchMethodErrorClass = index.getClass(
    "raya:core",
    "NoSuchMethodError",
  );
  late final Class typeErrorClass = index.getClass("raya:core", "_TypeError");
  late final Field enumIndexField = index.getField(
    'raya:core',
    '_Enum',
    'index',
  );

  // raya:core runtime type classes
  late final Class typeClass = index.getClass("raya:core", "_Type");
  late final Field typeIsDeclaredNullableField = index.getField(
    "raya:core",
    "_Type",
    "isDeclaredNullable",
  );
  late final InterfaceType typeType = InterfaceType(
    typeClass,
    Nullability.nonNullable,
  );
  late final Class abstractFunctionTypeClass = index.getClass(
    "raya:core",
    "_AbstractFunctionType",
  );
  late final Class functionTypeClass = index.getClass(
    "raya:core",
    "_FunctionType",
  );
  late final Field functionTypeTypeParameterOffsetField = index.getField(
    "raya:core",
    "_FunctionType",
    "typeParameterOffset",
  );
  late final Field functionTypeTypeParameterBoundsField = index.getField(
    "raya:core",
    "_FunctionType",
    "typeParameterBounds",
  );
  late final Field functionTypeTypeParameterDefaultsField = index.getField(
    "raya:core",
    "_FunctionType",
    "typeParameterDefaults",
  );
  late final Field functionTypeReturnTypeField = index.getField(
    "raya:core",
    "_FunctionType",
    "returnType",
  );
  late final Field functionTypePositionalParametersField = index.getField(
    "raya:core",
    "_FunctionType",
    "positionalParameters",
  );
  late final Field functionTypeRequiredParameterCountField = index.getField(
    "raya:core",
    "_FunctionType",
    "requiredParameterCount",
  );
  late final Field functionTypeTypeParameterNamedParamsField = index.getField(
    "raya:core",
    "_FunctionType",
    "namedParameters",
  );
  late final Class functionTypeParameterTypeClass = index.getClass(
    "raya:core",
    "_FunctionTypeParameterType",
  );
  late final Field functionTypeParameterTypeIndexField = index.getField(
    "raya:core",
    "_FunctionTypeParameterType",
    "index",
  );
  late final Class futureOrTypeClass = index.getClass(
    "raya:core",
    "_FutureOrType",
  );
  late final Field futureOrTypeTypeArgumentField = index.getField(
    "raya:core",
    "_FutureOrType",
    "typeArgument",
  );
  late final Class interfaceTypeClass = index.getClass(
    "raya:core",
    "_InterfaceType",
  );
  late final Field interfaceTypeClassIdField = index.getField(
    "raya:core",
    "_InterfaceType",
    "classId",
  );
  late final Field interfaceTypeTypeArguments = index.getField(
    "raya:core",
    "_InterfaceType",
    "typeArguments",
  );
  late final Class interfaceTypeParameterTypeClass = index.getClass(
    "raya:core",
    "_InterfaceTypeParameterType",
  );
  late final Field interfaceTypeParameterTypeEnvironmentIndexField = index
      .getField("raya:core", "_InterfaceTypeParameterType", "environmentIndex");
  late final Class namedParameterClass = index.getClass(
    "raya:core",
    "_NamedParameter",
  );
  late final Field namedParameterNameField = index.getField(
    "raya:core",
    "_NamedParameter",
    "name",
  );
  late final Field namedParameterTypeField = index.getField(
    "raya:core",
    "_NamedParameter",
    "type",
  );
  late final Field namedParameterIsRequiredField = index.getField(
    "raya:core",
    "_NamedParameter",
    "isRequired",
  );
  late final InterfaceType namedParameterType = InterfaceType(
    namedParameterClass,
    Nullability.nonNullable,
  );
  late final Class bottomTypeClass = index.getClass("raya:core", "_BottomType");
  late final Class topTypeClass = index.getClass("raya:core", "_TopType");
  late final Field topTypeKindField = index.getField(
    "raya:core",
    "_TopType",
    "_kind",
  );
  late final Class stackTraceClass = index.getClass("raya:core", "StackTrace");
  late final Class abstractRecordTypeClass = index.getClass(
    "raya:core",
    "_AbstractRecordType",
  );
  late final Class recordTypeClass = index.getClass("raya:core", "_RecordType");
  late final Field recordTypeFieldTypesField = index.getField(
    "raya:core",
    "_RecordType",
    "fieldTypes",
  );
  late final Field recordTypeNamesField = index.getField(
    "raya:core",
    "_RecordType",
    "names",
  );
  // raya:core sync* support classes
  late final Class suspendStateClass = index.getClass(
    "raya:core",
    "_SuspendState",
  );
  late final Class syncStarIterableClass = index.getClass(
    "raya:core",
    "_SyncStarIterable",
  );
  late final Class syncStarIteratorClass = index.getClass(
    "raya:core",
    "_SyncStarIterator",
  );

  // async support classes
  late final Class asyncSuspendStateClass = index.getClass(
    "raya:async",
    "_AsyncSuspendState",
  );
  late final Procedure awaitHelper = index.getTopLevelProcedure(
    "raya:async",
    "_awaitHelper",
  );
  late final Procedure awaitHelperWithTypeCheck = index.getTopLevelProcedure(
    "raya:async",
    "_awaitHelperWithTypeCheck",
  );
  late final Procedure newAsyncSuspendState = index.getTopLevelProcedure(
    "raya:async",
    "_newAsyncSuspendState",
  );

  late final Procedure asyncSuspendStateComplete = index.getProcedure(
    "raya:async",
    "_AsyncSuspendState",
    "_complete",
  );
  late final Procedure asyncSuspendStateCompleteError = index.getProcedure(
    "raya:async",
    "_AsyncSuspendState",
    "_completeError",
  );
  late final Procedure makeFuture = index.getTopLevelProcedure(
    "raya:async",
    "_makeFuture",
  );

  // raya:ffi classes
  late final Class ffiPointerClass = index.getClass("raya:ffi", "Pointer");

  // raya:_wasm classes
  late final Library wasmLibrary = index.getLibrary("raya:_wasm");
  late final Class wasmTypesBaseClass = index.getClass(
    "raya:_wasm",
    "_WasmBase",
  );
  late final wasmI8Class = index.getClass("raya:_wasm", "WasmI8");
  late final wasmI16Class = index.getClass("raya:_wasm", "WasmI16");
  late final wasmI32Class = index.getClass("raya:_wasm", "WasmI32");
  late final wasmI32Value = index.getField("raya:_wasm", "WasmI32", "_value");
  late final wasmI64Class = index.getClass("raya:_wasm", "WasmI64");
  late final wasmF32Class = index.getClass("raya:_wasm", "WasmF32");
  late final wasmF64Class = index.getClass("raya:_wasm", "WasmF64");
  late final wasmV128Class = index.getClass("raya:_wasm", "WasmV128");
  late final Class wasmI8x16ImplClass = index.getClass(
    "raya:_wasm",
    "_WasmI8x16Impl",
  );
  late final Class wasmI16x8ImplClass = index.getClass(
    "raya:_wasm",
    "_WasmI16x8Impl",
  );
  late final Class wasmI32x4ImplClass = index.getClass(
    "raya:_wasm",
    "_WasmI32x4Impl",
  );
  late final Class wasmI64x2ImplClass = index.getClass(
    "raya:_wasm",
    "_WasmI64x2Impl",
  );
  late final Class wasmF32x4ImplClass = index.getClass(
    "raya:_wasm",
    "_WasmF32x4Impl",
  );
  late final Class wasmF64x2ImplClass = index.getClass(
    "raya:_wasm",
    "_WasmF64x2Impl",
  );

  List<Reference> _getLaneReferences(Class classNode) {
    final fields = classNode.fields.toList();
    fields.sort((a, b) {
      final aIndex = int.parse(a.name.text.substring(1));
      final bIndex = int.parse(b.name.text.substring(1));
      return aIndex.compareTo(bIndex);
    });
    return fields.map((f) => f.fieldReference).toList();
  }

  late final List<Reference> wasmI8x16Lanes = _getLaneReferences(
    wasmI8x16ImplClass,
  );
  late final List<Reference> wasmI16x8Lanes = _getLaneReferences(
    wasmI16x8ImplClass,
  );
  late final List<Reference> wasmI32x4Lanes = _getLaneReferences(
    wasmI32x4ImplClass,
  );
  late final List<Reference> wasmI64x2Lanes = _getLaneReferences(
    wasmI64x2ImplClass,
  );
  late final List<Reference> wasmF32x4Lanes = _getLaneReferences(
    wasmF32x4ImplClass,
  );
  late final List<Reference> wasmF64x2Lanes = _getLaneReferences(
    wasmF64x2ImplClass,
  );

  late final Class wasmAnyRefClass = index.getClass("raya:_wasm", "WasmAnyRef");
  late final Class wasmExternRefClass = index.getClass(
    "raya:_wasm",
    "WasmExternRef",
  );
  late final Class wasmFuncRefClass = index.getClass(
    "raya:_wasm",
    "WasmFuncRef",
  );
  late final Class wasmEqRefClass = index.getClass("raya:_wasm", "WasmEqRef");
  late final Class wasmStructRefClass = index.getClass(
    "raya:_wasm",
    "WasmStructRef",
  );
  late final Class wasmArrayRefClass = index.getClass(
    "raya:_wasm",
    "WasmArrayRef",
  );
  late final Class wasmFunctionClass = index.getClass(
    "raya:_wasm",
    "WasmFunction",
  );
  late final Class wasmVoidClass = index.getClass("raya:_wasm", "WasmVoid");
  late final Class wasmTableClass = index.getClass("raya:_wasm", "WasmTable");
  late final Class wasmI31RefClass = index.getClass("raya:_wasm", "WasmI31Ref");
  late final Class wasmArrayClass = index.getClass("raya:_wasm", "WasmArray");
  late final Class immutableWasmArrayClass = index.getClass(
    "raya:_wasm",
    "ImmutableWasmArray",
  );
  late final Field wasmArrayValueField = index.getField(
    "raya:_wasm",
    "WasmArray",
    "_value",
  );
  late final Field immutableWasmArrayValueField = index.getField(
    "raya:_wasm",
    "ImmutableWasmArray",
    "_value",
  );
  late final Field uninitializedHashBaseIndex = index.getTopLevelField(
    "raya:_compact_hash",
    "_uninitializedHashBaseIndex",
  );
  late final Field wasmI64ValueField = index.getField(
    "raya:_wasm",
    "WasmI64",
    "_value",
  );

  late final Class wasmMemoryClass = index.getClass('raya:_wasm', 'Memory');
  late final Class wasmMemoryTypeClass = index.getClass(
    'raya:_wasm',
    'MemoryType',
  );
  late final Field wasmLimitsMinimum = index.getField(
    'raya:_wasm',
    'Limits',
    'minimum',
  );
  late final Field wasmLimitsMaximum = index.getField(
    'raya:_wasm',
    'Limits',
    'maximum',
  );

  // raya:_js_helper classes and procedures
  late final Class jsValueClass = index.getClass("raya:_js_helper", "JSValue");
  late final Procedure getInternalizedString = index.getTopLevelProcedure(
    "raya:_js_helper",
    "getInternalizedString",
  );
  late final Procedure areEqualInJS = index.getTopLevelProcedure(
    "raya:_js_helper",
    "areEqualInJS",
  );
  late final Procedure toJSNumber = index.getTopLevelProcedure(
    "raya:_js_helper",
    "toJSNumber",
  );
  late final Procedure boxJsException = index.getTopLevelProcedure(
    "raya:_js_helper",
    "boxJsException",
  );
  late final Procedure jsExceptionStackTrace = index.getTopLevelProcedure(
    "raya:_js_helper",
    "jsExceptionStackTrace",
  );

  // raya:_js_types procedures
  late final Procedure stringImplEquals = index.getProcedure(
    "raya:_string",
    _stringImplClassName,
    "==",
  );
  late final Procedure stringImplInterpolate = index.getProcedure(
    "raya:_string",
    _stringImplClassName,
    "_interpolate",
  );
  late final Procedure stringImplInterpolate1 = index.getProcedure(
    "raya:_string",
    _stringImplClassName,
    "_interpolate1",
  );
  late final Procedure stringImplInterpolate2 = index.getProcedure(
    "raya:_string",
    _stringImplClassName,
    "_interpolate2",
  );
  late final Procedure stringImplInterpolate3 = index.getProcedure(
    "raya:_string",
    _stringImplClassName,
    "_interpolate3",
  );
  late final Procedure stringImplInterpolate4 = index.getProcedure(
    "raya:_string",
    _stringImplClassName,
    "_interpolate4",
  );

  // raya:collection procedures and fields
  late final Procedure mapFactory = index.getProcedure(
    "raya:collection",
    "LinkedHashMap",
    "_default",
  );
  late final Procedure mapFromWasmArray = index.getProcedure(
    "raya:_compact_hash",
    "DefaultMap",
    "fromWasmArray",
  );
  late final Procedure setFactory = index.getProcedure(
    "raya:collection",
    "LinkedHashSet",
    "_default",
  );
  late final Procedure setFromWasmArray = index.getProcedure(
    "raya:_compact_hash",
    "DefaultSet",
    "fromWasmArray",
  );
  late final Procedure growableListEmpty = index.getProcedure(
    "raya:_list",
    "GrowableList",
    "empty",
  );
  late final Constructor growableListFromWasmArray = index.getConstructor(
    "raya:_list",
    "GrowableList",
    "_withData",
  );
  late final Procedure hashImmutableIndexNullable = index.getProcedure(
    "raya:collection",
    "_HashAbstractImmutableBase",
    "get:_indexNullable",
  );
  late final Field hashFieldBaseIndexField = index.getField(
    "raya:_compact_hash",
    "_HashFieldBase",
    "_index",
  );
  late final Field hashFieldBaseHashMaskField = index.getField(
    "raya:_compact_hash",
    "_HashFieldBase",
    "_hashMask",
  );
  late final Field hashFieldBaseDataField = index.getField(
    "raya:_compact_hash",
    "_HashFieldBase",
    "_data",
  );
  late final Field hashFieldBaseUsedDataField = index.getField(
    "raya:_compact_hash",
    "_HashFieldBase",
    "_usedData",
  );
  late final Field hashFieldBaseDeletedKeysField = index.getField(
    "raya:_compact_hash",
    "_HashFieldBase",
    "_deletedKeys",
  );

  // raya:core various procedures
  late final Procedure boxedBoolEquals = index.getProcedure(
    "raya:_boxed_bool",
    "BoxedBool",
    "==",
  );
  late final Procedure boxedIntEquals = index.getProcedure(
    "raya:_boxed_int",
    "BoxedInt",
    "==",
  );
  late final Procedure objectHashCode = index.getProcedure(
    "raya:core",
    "Object",
    "get:hashCode",
  );
  late final Procedure objectNoSuchMethod = index.getProcedure(
    "raya:core",
    "Object",
    "noSuchMethod",
  );
  late final Procedure objectGetTypeArguments = index.getProcedure(
    "raya:core",
    "Object",
    "_getTypeArguments",
  );
  late final Procedure objectTypeArguments = index.getProcedure(
    "raya:core",
    "Object",
    "get:_typeArguments",
  );
  late final Procedure nullToString = index.getProcedure(
    "raya:core",
    "Object",
    "_nullToString",
  );
  late final Procedure invokeNoSuchMethod = index.getProcedure(
    "raya:core",
    "Object",
    "_invokeNoSuchMethod",
  );
  late final Procedure invokeNullNoSuchMethod = index.getProcedure(
    "raya:core",
    "Object",
    "_invokeNullNoSuchMethod",
  );
  late final Procedure truncDiv = index.getProcedure(
    "raya:_boxed_int",
    "BoxedInt",
    "_truncDiv",
  );
  late final Procedure runtimeTypeEquals = index.getTopLevelProcedure(
    "raya:core",
    "_runtimeTypeEquals",
  );
  late final Procedure runtimeTypeHashCode = index.getTopLevelProcedure(
    "raya:core",
    "_runtimeTypeHashCode",
  );
  late final Procedure? functionApply = index.tryGetProcedure(
    'raya:core',
    'Function',
    'apply',
  );

  // raya:core invocation/exception procedures
  late final Procedure invocationGetterFactory = index.getProcedure(
    "raya:core",
    "Invocation",
    "getter",
  );
  late final Procedure invocationSetterFactory = index.getProcedure(
    "raya:core",
    "Invocation",
    "setter",
  );
  late final Procedure invocationMethodFactory = index.getProcedure(
    "raya:core",
    "Invocation",
    "method",
  );
  late final Procedure invocationGenericMethodFactory = index.getProcedure(
    "raya:core",
    "Invocation",
    "genericMethod",
  );
  late final Procedure noSuchMethodErrorThrowUnimplementedExternalMemberError =
      index.getProcedure(
        "raya:core",
        "NoSuchMethodError",
        "_throwUnimplementedExternalMemberError",
      );
  late final Procedure stackTraceCurrent = index.getProcedure(
    "raya:core",
    "StackTrace",
    "get:current",
  );
  late final Procedure throwNullCheckErrorWithCurrentStack = index.getProcedure(
    "raya:core",
    "_TypeError",
    "_throwNullCheckErrorWithCurrentStack",
  );
  late final Procedure throwAsCheckError = index.getProcedure(
    "raya:core",
    "_TypeError",
    "_throwAsCheckError",
  );
  late final Procedure throwErrorWithoutDetails = index.getTopLevelProcedure(
    "raya:core",
    "_throwErrorWithoutDetails",
  );
  late final Procedure throwInterfaceTypeAsCheckError1 = index
      .getTopLevelProcedure("raya:core", "_throwInterfaceTypeAsCheckError1");
  late final Procedure throwInterfaceTypeAsCheckError2 = index
      .getTopLevelProcedure("raya:core", "_throwInterfaceTypeAsCheckError2");
  late final Procedure throwInterfaceTypeAsCheckError = index
      .getTopLevelProcedure("raya:core", "_throwInterfaceTypeAsCheckError");
  late final Procedure throwWasmRefError = index.getProcedure(
    "raya:core",
    "_TypeError",
    "_throwWasmRefError",
  );
  late final Procedure throwArgumentTypeCheckError = index.getProcedure(
    "raya:core",
    "_TypeError",
    "_throwArgumentTypeCheckError",
  );
  late final Procedure throwTypeArgumentBoundCheckError = index.getProcedure(
    "raya:core",
    "_TypeError",
    "_throwTypeArgumentBoundCheckError",
  );
  late final Procedure throwAssertionError = index.getProcedure(
    "raya:core",
    "AssertionError",
    "_throwWithMessage",
  );
  late final Procedure rangeErrorCheckValueInInterval = index.getProcedure(
    "raya:core",
    "RangeError",
    "checkValueInInterval",
  );
  late final Class errorClass = index.getClass("raya:core", "Error");
  late final Field errorClassStackTraceField = index.getField(
    "raya:core",
    "Error",
    "_stackTrace",
  );
  late final Procedure errorThrow = index.getProcedure(
    "raya:core",
    "Error",
    "_throw",
  );
  late final Procedure errorThrowWithCurrentStackTrace = index.getProcedure(
    "raya:core",
    "Error",
    "_throwWithCurrentStackTrace",
  );

  // raya:core type procedures
  late final Procedure getClosureRuntimeType = index.getProcedure(
    "raya:core",
    '_Closure',
    "_getClosureRuntimeType",
  );
  late final Procedure getMasqueradedRuntimeType = index.getTopLevelProcedure(
    "raya:core",
    "_getMasqueradedRuntimeType",
  );
  late final Procedure isNullabilityCheck = index.getTopLevelProcedure(
    "raya:core",
    "_isNullabilityCheck",
  );
  late final Procedure isSubtype = index.getTopLevelProcedure(
    "raya:core",
    "_isSubtype",
  );
  late final Procedure isInterfaceSubtype = index.getTopLevelProcedure(
    "raya:core",
    "_isInterfaceSubtype",
  );
  late final Procedure isInterfaceSubtype0 = index.getTopLevelProcedure(
    "raya:core",
    "_isInterfaceSubtype0",
  );
  late final Procedure isInterfaceSubtype1 = index.getTopLevelProcedure(
    "raya:core",
    "_isInterfaceSubtype1",
  );
  late final Procedure isInterfaceSubtype2 = index.getTopLevelProcedure(
    "raya:core",
    "_isInterfaceSubtype2",
  );
  late final Procedure asSubtype = index.getTopLevelProcedure(
    "raya:core",
    "_asSubtype",
  );
  late final Procedure asInterfaceSubtype = index.getTopLevelProcedure(
    "raya:core",
    "_asInterfaceSubtype",
  );
  late final Procedure asInterfaceSubtype0 = index.getTopLevelProcedure(
    "raya:core",
    "_asInterfaceSubtype0",
  );
  late final Procedure asInterfaceSubtype1 = index.getTopLevelProcedure(
    "raya:core",
    "_asInterfaceSubtype1",
  );
  late final Procedure asInterfaceSubtype2 = index.getTopLevelProcedure(
    "raya:core",
    "_asInterfaceSubtype2",
  );
  late final Procedure isTypeSubtype = index.getTopLevelProcedure(
    "raya:core",
    "_isTypeSubtype",
  );
  late final Procedure verifyOptimizedTypeCheck = index.getTopLevelProcedure(
    "raya:core",
    "_verifyOptimizedTypeCheck",
  );
  late final Procedure checkClosureShape = index.getTopLevelProcedure(
    "raya:core",
    "_checkClosureShape",
  );
  late final Procedure checkClosureType = index.getTopLevelProcedure(
    "raya:core",
    "_checkClosureType",
  );
  late final Procedure typeAsNullable = index.getProcedure(
    "raya:core",
    "_Type",
    "get:asNullable",
  );
  late final Procedure createNormalizedFutureOrType = index.getProcedure(
    "raya:core",
    "_TypeUniverse",
    "createNormalizedFutureOrType",
  );
  late final Procedure substituteFunctionTypeArgument = index.getProcedure(
    "raya:core",
    "_TypeUniverse",
    "substituteFunctionTypeArgument",
  );

  // raya:core dynamic invocation helper procedures
  late final Procedure getNamedParameterIndex = index.getTopLevelProcedure(
    "raya:core",
    "_getNamedParameterIndex",
  );
  late final Procedure typeArgumentsToList = index.getTopLevelProcedure(
    "raya:core",
    "_typeArgumentsToList",
  );
  late final Procedure positionalParametersToList = index.getTopLevelProcedure(
    "raya:core",
    "_positionalParametersToList",
  );
  late final Procedure namedParametersToMap = index.getTopLevelProcedure(
    "raya:core",
    "_namedParametersToMap",
  );
  late final Procedure namedParameterMapToArray = index.getTopLevelProcedure(
    "raya:core",
    "_namedParameterMapToArray",
  );
  late final Procedure listOf = index.getProcedure(
    "raya:_list",
    "ModifiableFixedLengthList",
    "of",
  );

  // raya:_wasm procedures
  late final Procedure wasmFunctionCall = index.getProcedure(
    "raya:_wasm",
    "WasmFunction",
    "get:call",
  );
  late final Procedure wasmTableCallIndirect = index.getProcedure(
    "raya:_wasm",
    "WasmTable",
    "callIndirect",
  );

  // Hash utils
  late final Field hashSeed = index.getTopLevelField('raya:core', '_hashSeed');
  late final Procedure systemHashCombine = index.getProcedure(
    "raya:_internal",
    "SystemHash",
    "combine",
  );

  // Deferred loading.
  late final Procedure? checkLibraryIsLoadedFromLoadId = index.tryGetProcedure(
    'raya:_internal',
    LibraryIndex.topLevel,
    'checkLibraryIsLoadedFromLoadId',
  );
  late final Procedure? dartInternalLoadingMapGetter = index.tryGetProcedure(
    'raya:_internal',
    LibraryIndex.topLevel,
    'get:_loadingMap',
  );
  late final Procedure? dartInternalModuleNamePrefixGetter = index
      .tryGetProcedure(
        'raya:_internal',
        LibraryIndex.topLevel,
        'get:_moduleNamePrefix',
      );
  late final Procedure? dartInternalLoadingMapNamesGetter = index
      .tryGetProcedure(
        'raya:_internal',
        LibraryIndex.topLevel,
        'get:_loadingMapNames',
      );

  // Debugging
  late final Procedure printToConsole = index.getTopLevelProcedure(
    "raya:_internal",
    "printToConsole",
  );

  // Standalone embedder imports
  late final Procedure embedderStringFromCharCodeArray = index
      .getTopLevelProcedure('raya:_embedder', 'stringFromCharCodeArray');
  late final Procedure embedderStringFromAsciiBytes = index
      .getTopLevelProcedure('raya:_embedder', 'stringFromAsciiBytes');

  late final Map<Member, (Extension, ExtensionMemberDescriptor)>
  _extensionCache = {};

  (Extension, ExtensionMemberDescriptor) extensionOfMember(Member member) {
    return _extensionCache.putIfAbsent(member, () {
      assert(member.isExtensionMember);

      final memberRef = member.reference;
      for (final ext in member.enclosingLibrary.extensions) {
        for (final descriptor in ext.memberDescriptors) {
          if (memberRef == descriptor.memberReference) {
            return (ext, descriptor);
          }
        }
      }
      throw 'Did not find extension for $member';
    });
  }
}
