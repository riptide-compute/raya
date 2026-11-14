// `StructList`, a fixed-length list of `@pragma('sc:value')` instances
// (Splart SP-005, docs/engine/splart.md). Splart's SDK tests carry a copy of
// this file (`runtime/tests/vm/dart/sc_struct_list_lib.dart`); keep the two
// identical: Splart's transformation (pkg/vm/lib/transformations/sc_struct.dart)
// relies on the shape below, found by its pragmas, not on the library's location.
//
// On stock Dart, in JIT, and for element types that aren't value classes, a
// StructList is a List of objects. When Splart compiles AOT and `T` is a value
// class known at the call site, `StructList<T>.filled` and `.fromBytes` build
// a generated subclass of `_BytesStructList` that stores the fields inline, in
// C layout (natural alignment, declaration order), with no per-element
// objects; `operator []` and `[]=` read and write the fields directly.
// _BytesStructList and its members are used only by the code Splart generates.
// ignore_for_file: unused_element

import 'dart:typed_data';

@pragma('sc:struct-list')
abstract class StructList<T extends Object> {
  StructList._();

  /// A list of [length] copies of [fill].
  factory StructList.filled(int length, T fill) => _ObjectStructList<T>.filled(length, fill);

  /// A list over [bytes] in C layout (for memory shared with native code, such
  /// as `Pointer<Uint8>.asTypedList`). Needs Splart AOT and a value class `T`.
  factory StructList.fromBytes(Uint8List bytes) =>
      throw UnsupportedError('StructList.fromBytes needs Splart AOT and a value class');

  /// The size of one element in bytes (C layout). Needs Splart AOT and a value
  /// class `T`; elsewhere -1.
  static int sizeOf<T extends Object>() => -1;

  int get length;

  T operator [](int index);

  void operator []=(int index, T value);

  /// The elements' storage, in C layout, when they are stored inline; null when
  /// the elements are objects. Pass `bytes.address` to a leaf FFI call to hand
  /// the array to native code without copying.
  Uint8List? get bytes;
}

final class _ObjectStructList<T extends Object> extends StructList<T> {
  final List<T> _items;
  _ObjectStructList.filled(int length, T fill)
      : _items = List<T>.filled(length, fill),
        super._();

  @override
  int get length => _items.length;

  @override
  T operator [](int index) => _items[index];

  @override
  void operator []=(int index, T value) => _items[index] = value;

  @override
  Uint8List? get bytes => null;
}

/// The base of the generated inline-storage lists. Views of every width share
/// one buffer; the generated accessors index them with constant strides, after
/// one index check.
@pragma('sc:struct-list-bytes')
abstract class _BytesStructList<T extends Object> extends StructList<T> {
  @override
  final Uint8List bytes;
  // One byte per element over the same memory: indexing it is the index check,
  // a bounds check the VM can CSE and remove in counted loops (with `length`
  // read from it, `i < list.length` proves the check).
  final Uint8List _guard;
  final Uint8List _u8;
  final Float32List _f32;
  final Float64List _f64;
  final Int64List _i64;
  final Float32x4List _f32x4;

  _BytesStructList._(Uint8List bytes, int stride, int align)
      : bytes = _checked(bytes, stride, align),
        _guard = Uint8List.view(bytes.buffer, bytes.offsetInBytes, bytes.lengthInBytes ~/ stride),
        _u8 = bytes,
        _f32 = align >= 4
            ? Float32List.view(bytes.buffer, bytes.offsetInBytes, bytes.lengthInBytes >> 2)
            : Float32List(0),
        _f64 = align >= 8
            ? Float64List.view(bytes.buffer, bytes.offsetInBytes, bytes.lengthInBytes >> 3)
            : Float64List(0),
        _i64 = align >= 8
            ? Int64List.view(bytes.buffer, bytes.offsetInBytes, bytes.lengthInBytes >> 3)
            : Int64List(0),
        _f32x4 = align >= 16
            ? Float32x4List.view(bytes.buffer, bytes.offsetInBytes, bytes.lengthInBytes >> 4)
            : Float32x4List(0),
        super._();

  static Uint8List _checked(Uint8List bytes, int stride, int align) {
    if (bytes.lengthInBytes % stride != 0) {
      throw ArgumentError('${bytes.lengthInBytes} bytes is not a whole number of $stride-byte elements');
    }
    if (bytes.offsetInBytes % align != 0) {
      throw ArgumentError('the elements need $align-byte alignment; the bytes start at offset ${bytes.offsetInBytes}');
    }
    return bytes;
  }

  @override
  @pragma('vm:prefer-inline')
  int get length => _guard.length;

  @pragma('vm:prefer-inline')
  void _check(int index) {
    _guard[index];
  }

  void _fill(T value) {
    for (var i = 0; i < length; i++) {
      this[i] = value;
    }
  }

  static Uint8List _alloc(int length, int stride) => Uint8List(length * stride);

  // Field access for the generated accessors, which call _check first; strides
  // and offsets are in units of the view's element. The views cover all of
  // `bytes`, so a checked index never leaves them.
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  double _getF32(int i, int stride, int offset) => _f32[i * stride + offset];
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  void _setF32(int i, int stride, int offset, double v) => _f32[i * stride + offset] = v;
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  double _getF64(int i, int stride, int offset) => _f64[i * stride + offset];
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  void _setF64(int i, int stride, int offset, double v) => _f64[i * stride + offset] = v;
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  int _getI64(int i, int stride, int offset) => _i64[i * stride + offset];
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  void _setI64(int i, int stride, int offset, int v) => _i64[i * stride + offset] = v;
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  bool _getBool(int i, int stride, int offset) => _u8[i * stride + offset] != 0;
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  void _setBool(int i, int stride, int offset, bool v) => _u8[i * stride + offset] = v ? 1 : 0;
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  Float32x4 _getF32x4(int i, int stride, int offset) => _f32x4[i * stride + offset];
  @pragma('vm:prefer-inline')
  @pragma('vm:unsafe:no-bounds-checks')
  void _setF32x4(int i, int stride, int offset, Float32x4 v) => _f32x4[i * stride + offset] = v;
}
