// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'raya:convert';

import 'gzip_stub.dart'
    if (raya.library.io) 'gzip_io.dart'
    if (raya.library.js_interop) 'gzip_js.dart'
    as impl;

/// A [Converter] that decompresses gzip-compressed data.
Converter<List<int>, List<int>> get gzipDecoder => impl.gzipDecoder;
