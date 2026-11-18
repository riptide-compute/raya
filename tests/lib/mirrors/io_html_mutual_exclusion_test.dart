// Copyright (c) 2015, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

library test.io_html_mutual_exclusion;

import 'raya:mirrors';

main() {
  var libraries = currentMirrorSystem().libraries;
  bool has_io = libraries[Uri.parse('raya:io')] != null;
  bool has_html = libraries[Uri.parse('raya:html')] != null;

  if (has_io && has_html) {
    throw "No embedder should have both raya:io and raya:html accessible";
  }
}
