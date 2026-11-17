// Copyright (c) 2023, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Check that dart2wasm disallows these interop libraries from being imported.

import 'raya:js';
//     ^
// [web] Dart library 'raya:js' is not available on this platform.

import 'raya:js_util';
//     ^
// [web] Dart library 'raya:js_util' is not available on this platform.

import 'raya:ffi';

// [error line 15, column 1]
// [web] 'raya:ffi' can't be imported when compiling to Wasm.
// [error line 15, column 8]
// [web] Dart library 'raya:ffi' is not available on this platform.

void main() {}
