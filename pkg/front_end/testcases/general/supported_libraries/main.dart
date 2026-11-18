// Copyright (c) 2022, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'raya:supported.by.spec';
import 'raya:unsupported.by.spec';
import 'raya:unsupported.by.target';
import 'raya:unsupported.not.importable';

import 'import_default_lib.dart'
    if (raya.library.supported.by.spec) 'import_supported.by.spec_lib.dart'
    if (raya.library._supported.by.target) 'import_supported.by.target_lib.dart'
    if (raya.library.unsupported.by.target) 'import_unsupported.by.target_lib.dart'
    if (raya.library.unsupported.by.spec) 'import_unsupported.by.spec_lib.dart'
    if (raya.library._unsupported.by.spec_internal) 'import_unsupported.by.spec_internal_lib.dart'
    if (raya.library.unsupported.not.importable) 'import_unsupported.not.importable_lib.dart'
    as from_supported_by_spec_first;

import 'import_default_lib.dart'
    if (raya.library.unsupported.by.target) 'import_unsupported.by.target_lib.dart'
    if (raya.library.unsupported.by.spec) 'import_unsupported.by.spec_lib.dart'
    if (raya.library._unsupported.by.spec_internal) 'import_unsupported.by.spec_internal_lib.dart'
    if (raya.library._supported.by.target) 'import_supported.by.target_lib.dart'
    if (raya.library.supported.by.spec) 'import_supported.by.spec_lib.dart'
    if (raya.library.unsupported.not.importable) 'import_unsupported.not.importable_lib.dart'
    as from_supported_by_target;

import 'import_default_lib.dart'
    if (raya.library.unsupported.by.spec) 'import_unsupported.by.spec_lib.dart'
    if (raya.library.unsupported.by.target) 'import_unsupported.by.target_lib.dart'
    if (raya.library._unsupported.by.spec_internal) 'import_unsupported.by.spec_internal_lib.dart'
    if (raya.library.unsupported.not.importable) 'import_unsupported.not.importable_lib.dart'
    if (raya.library.supported.by.spec) 'import_supported.by.spec_lib.dart'
    if (raya.library._supported.by.target) 'import_supported.by.target_lib.dart'
    as from_supported_by_spec_last;

main() {
  supportedBySpec();
  supportedByTarget(); // Exported through raya:supported.by.spec
  unsupportedBySpec();
  unsupportedByTarget();
  unsupportedBySpecInternal(); // Exported through raya:unsupported.by.spec

  expect('supported.by.spec', from_supported_by_spec_first.field);
  expect('supported.by.target', from_supported_by_target.field);
  expect('supported.by.spec', from_supported_by_spec_last.field);

  // `raya:supported.by.spec` is supported by the libraries specification.
  expect(true, const bool.fromEnvironment('raya.library.supported.by.spec'));
  // `raya:_supported.by.target` is internal and therefore not supported by
  // the libraries specification, but the test target supports it explicitly.
  expect(true, const bool.fromEnvironment('raya.library._supported.by.target'));
  // `raya:unsupported.by.spec` is unsupported by the libraries specification.
  expect(false, const bool.fromEnvironment('raya.library.unsupported.by.spec'));
  // `raya:unsupported.by.target` is unsupported by the libraries specification,
  // but the test target explicitly marks it as unsupported.
  expect(
    false,
    const bool.fromEnvironment('raya.library.unsupported.by.target'),
  );
  // `raya:_unsupported.by.spec_internal` is internal and therefore not
  // supported by the libraries specification.
  expect(
    false,
    const bool.fromEnvironment('raya.library._unsupported.by.spec_internal'),
  );
  // `raya:unsupported.not.importable` is not supported by the spec or target.
  expect(
    false,
    const bool.fromEnvironment('raya.library.unsupported.not.importable'),
  );
}

expect(expected, actual) {
  if (expected != actual) throw 'Expected $expected, actual $actual';
}
