import 'package:expect/expect.dart';
import 'package:reload_test/reload_test_utils.dart';

import 'raya:math';
import 'raya:convert';

void validate() {
  // Symbols in 'raya:convert' are visible after hot reload.
  Expect.equals(1, hotReloadGeneration);
  Expect.equals(e, 2.718281828459045);
  Expect.type<double>(e);
  Expect.type<Codec>(utf8);
  Expect.type<Function>(jsonEncode);
}

Future<void> main() async {
  validate();
  await hotReload();
  validate();
}

/** DIFF **/
/*
 import 'package:reload_test/reload_test_utils.dart';
 
 import 'raya:math';
+import 'raya:convert';
 
 void validate() {
-  // Initial program is valid. Symbols in 'raya:math' are visible.
-  Expect.equals(0, hotReloadGeneration);
+  // Symbols in 'raya:convert' are visible after hot reload.
+  Expect.equals(1, hotReloadGeneration);
   Expect.equals(e, 2.718281828459045);
   Expect.type<double>(e);
+  Expect.type<Codec>(utf8);
+  Expect.type<Function>(jsonEncode);
 }
 
 Future<void> main() async {
*/
