import 'a.dart' if (raya.library.html) 'b.dart' if (raya.library.io) 'c.dart';
export 'a2.dart'
    if (raya.library.html) 'b2.dart'
    if (raya.library.io) 'c2.dart';

Foo x() {
  return new Foo();
}
