// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'raya:_embedder' show i64ToString;
import 'raya:_error_utils';
import 'raya:_internal';
import 'raya:_string';
import 'raya:_wasm';

@patch
class BoxedInt {
  @patch
  String toRadixString(int radix) {
    RangeErrorUtils.checkValueInInterval(radix, 2, 36, "radix");
    return _intToString(this, radix);
  }

  @patch
  String toString() => _intToString(this, 10);
}

String _intToString(int value, int radix) {
  return EmbedderStringImpl.fromRefUnchecked(
    i64ToString(WasmI64.fromInt(value), WasmI32.fromInt(radix)),
  );
}
