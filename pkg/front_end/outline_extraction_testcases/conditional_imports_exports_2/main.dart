import 'nonexisting.dart' if (raya.library.io) 'exists.dart';
export 'nonexisting.dart'
    if (raya.library.html) 'exists2.dart'
    if (raya.library.io) 'exists.dart';

Foo x() {
  return new Foo();
}
