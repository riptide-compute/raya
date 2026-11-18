#!/usr/bin/env bash
# Copyright (c) 2025, the Dart project authors.  Please see the AUTHORS file
# for details. All rights reserved. Use of this source code is governed by a
# BSD-style license that can be found in the LICENSE file.
set -ex

# 'dart' starts absent
! dart

# Install package
dpkg -i "$1"

# Write test program
echo 'main() { print("Hello, world!"); }' > /tmp/hello.ray

# Test dart2js
raya compile js /tmp/hello.ray

# Test analyzer
raya analyze /tmp/hello.ray

# Test VM JIT
dart /tmp/hello.ray

# Test VM AOT - proper library, dartaotruntime on PATH
raya compile aot-snapshot -o /tmp/libhello.so /tmp/hello.ray
dartaotruntime /tmp/libhello.so

# Test VM AOT - self-contained executable
raya compile exe -o /tmp/hello.exe /tmp/hello.ray
/tmp/hello.exe

# Uninstall package
dpkg -r dart

# 'dart' was removed
! dart
