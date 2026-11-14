// Splorbird linker guard (SP-010/011/012): the app. Same file in release/ and next/; only lib.dart changes.
import 'lib.dart';

void main() {
  print('version ${version()}');
  print('reveal ${reveal(3)}');
  final shapes = <Shape>[Circle(1.0), Square(2.0), Circle(0.5), Square(3.0)];
  var total = 0.0;
  for (var i = 0; i < 1000; i++) {
    for (final s in shapes) {
      total += s.area();
    }
  }
  print('areas ${total.toStringAsFixed(3)}');
  print('names ${shapes.map((s) => s.name).join(',')}');
  var acc = 0.0;
  for (var i = 0; i < 1000; i++) {
    acc = scale(acc + 1.0, 0.5);
  }
  print('scale ${acc.toStringAsFixed(6)}');
  var m = 0;
  for (var i = 0; i < 1000; i++) {
    m = mix(m, i);
  }
  print('mix $m');
  final c = Counter(10);
  for (var i = 0; i < 5; i++) {
    c.bump(i);
  }
  print('counter ${c.value} twice ${c.twice} ${c.describe()}');
  print('dot ${measure(const [1.0, 2.0, 3.0])}');
  print('greet ${greet('ada')}');
  print('safe ${safeParse('x')} ${safeParse('42')}');
}
