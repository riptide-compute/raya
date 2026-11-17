// Raya (SP-004): unit tests for the `data class` token desugaring (#1065).

import 'package:_fe_analyzer_shared/src/parser/raya_data_class.dart';
import 'package:_fe_analyzer_shared/src/scanner/scanner.dart';
import 'package:_fe_analyzer_shared/src/scanner/token.dart';
import 'package:test/test.dart';

/// Scans [source], desugars the first `data class`, and returns the result
/// and the lexemes joined by spaces.
(bool, String) run(String source) {
  Token first = scanString(source).tokens;
  Token? data;
  for (Token t = first; !t.isEof; t = t.next!) {
    if (t.lexeme == 'data') {
      data = t;
      break;
    }
  }
  // A leading token so `data` has a previous token to relink from.
  bool changed = desugarRayaDataClass(data!);
  Token head = changed && identical(first, data) ? data.next! : first;
  StringBuffer out = StringBuffer();
  for (Token t = head; !t.isEof; t = t.next!) {
    out.write('${t.lexeme} ');
  }
  return (changed, out.toString());
}

void main() {
  test('synthesizes the four members for a primary-constructor class', () {
    var (changed, out) = run('void f(); data class P(final int x, {final String? y});');
    expect(changed, isTrue);
    expect(out, isNot(contains('data class')));
    expect(out, contains('bool operator == ( Object other )'));
    expect(out, contains('int get hashCode'));
    expect(out, contains('String toString ( )'));
    expect(out, contains('P copyWith ( { Object ? x = _rayaDataAbsent , Object ? y = _rayaDataAbsent } )'));
    expect(out, contains('x as int'));
    expect(out, contains('y : identical ( y , _rayaDataAbsent ) ? this . y : y as String ?'));
  });

  test('keeps members the class declares itself', () {
    var (_, out) = run('void f(); data class P(final int x) { String toString() => "p"; }');
    expect(RegExp('toString').allMatches(out).length, 1);
    expect(out, contains('operator =='));
  });

  test('type parameters reach copyWith', () {
    var (_, out) = run('void f(); data class P<A, B extends Comparable<B>>(final A a, final B b);');
    expect(out, contains('P < A , B > copyWith'));
  });

  test('unsupported shapes are left alone', () {
    expect(run('void f(); data class P(int x);').$1, isFalse, reason: 'not a final field');
    expect(run('void f(); data class P.named(final int x);').$1, isFalse);
    expect(run('void f(); data class P { final int x = 1; }').$1, isFalse);
  });

  test('data class const keeps a const primary constructor', () {
    var (changed, out) = run('void f(); data class const P(final int x, {final String? y});');
    expect(changed, isTrue);
    expect(out, contains('class const P ( final int x'));
    expect(out, isNot(contains('data class')));
    expect(out, contains('bool operator == ( Object other )'));
    expect(out, contains('P copyWith ( { Object ? x = _rayaDataAbsent , Object ? y = _rayaDataAbsent } )'));
  });

  test('a parameter that is not a final field is reported and the class is left plain', () {
    for (var (src, bad) in [
      ('void f(); data class P(final int x, var int y);', 'var'),
      ('void f(); data class const P(int x);', 'int'),
      ('void f(); data class P({required String y});', 'String'),
    ]) {
      Token first = scanString(src).tokens;
      Token data = first;
      while (data.lexeme != 'data') {
        data = data.next!;
      }
      Token? reported;
      expect(desugarRayaDataClass(data, onNotFinal: (t) => reported = t), isTrue, reason: src);
      expect(reported?.lexeme, bad, reason: src);
      StringBuffer out = StringBuffer();
      for (Token t = first; !t.isEof; t = t.next!) {
        out.write('${t.lexeme} ');
      }
      expect(out.toString(), isNot(contains('data')), reason: src);
      expect(out.toString(), isNot(contains('copyWith')), reason: src);
    }
  });

  test('synthesized tokens sit past the end of the file, distinct per class', () {
    var src = 'void f(); data class P(final int x); data class Q(final int y);';
    Token first = scanString(src).tokens;
    List<Token> datas = [];
    for (Token t = first; !t.isEof; t = t.next!) {
      if (t.lexeme == 'data') datas.add(t);
    }
    for (var d in datas) {
      desugarRayaDataClass(d);
    }
    Set<int> offsets = {};
    for (Token t = first; !t.isEof; t = t.next!) {
      if (t.offset >= src.length) {
        expect(offsets.add(t.offset), isTrue, reason: 'duplicate offset ${t.offset} at ${t.lexeme}');
      }
    }
    expect(offsets, isNotEmpty);
  });
}
