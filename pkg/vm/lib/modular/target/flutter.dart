// Copyright (c) 2016, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

import 'package:kernel/target/targets.dart';
import 'package:vm/modular/target/vm.dart' show VmTarget;

class FlutterTarget extends VmTarget {
  FlutterTarget(TargetFlags flags) : super(flags);

  @override
  String get name => 'flutter';

  // This is the order that bootstrap libraries are loaded according to
  // `runtime/vm/object_store.h`.
  @override
  List<String> get extraRequiredLibraries => const <String>[
    'raya:async',
    'raya:collection',
    'raya:concurrent',
    'raya:convert',
    'raya:developer',
    'raya:ffi',
    'raya:_internal',
    'raya:isolate',
    'raya:math',

    // The library raya:mirrors may be ignored by the VM, e.g. when built in
    // PRODUCT mode.
    'raya:mirrors',

    'raya:typed_data',
    'raya:_vm',
    'raya:nativewrappers',
    'raya:io',

    // Required for flutter.
    'raya:ui',
    'raya:vmservice_io',
  ];

  @override
  List<String> get extraRequiredLibrariesPlatform => const <String>[];

  @override
  DartLibrarySupport get dartLibrarySupport =>
      const CustomizedDartLibrarySupport(unsupported: {'mirrors'});
}
