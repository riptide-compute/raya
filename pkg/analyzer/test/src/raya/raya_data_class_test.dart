// Raya (SP-004): the analyzer sees a `data class`'s synthesized members, so
// they resolve and IDE completion offers them.

import 'package:analyzer/dart/analysis/features.dart';
import 'package:analyzer/dart/analysis/utilities.dart';
import 'package:analyzer/dart/ast/ast.dart';
import 'package:analyzer/src/dart/analysis/experiments.dart';
import 'package:test/test.dart';

FeatureSet _features(List<String> flags) => FeatureSet.fromEnableFlags2(
  sdkLanguageVersion: ExperimentStatus.currentVersion,
  flags: flags,
);

void main() {
  const source = '''
data class Point(final int x, final int y, {final String? label}) {
  int get sum => x + y;
}
''';

  test('a data class has ==, hashCode, toString and copyWith', () {
    var unit = parseString(
      content: source,
      featureSet: _features(['raya-data-classes']),
    ).unit;
    var cls = unit.declarations.single as ClassDeclaration;
    var names = cls.body is BlockClassBody
        ? (cls.body as BlockClassBody).members
              .map((m) => switch (m) {
                MethodDeclaration m => m.name.lexeme,
                FieldDeclaration f => f.fields.variables.first.name.lexeme,
                _ => '',
              })
              .toSet()
        : <String>{};
    expect(names, containsAll(['sum', '==', 'hashCode', 'toString', 'copyWith']));
    var copyWith = (cls.body as BlockClassBody).members
        .whereType<MethodDeclaration>()
        .firstWhere((m) => m.name.lexeme == 'copyWith');
    expect(
      copyWith.parameters?.parameters.map((p) => p.name?.lexeme),
      ['x', 'y', 'label'],
    );
  });

  test('without the experiment `data class` is a syntax error', () {
    var result = parseString(
      content: source,
      featureSet: _features([]),
      throwIfDiagnostics: false,
    );
    expect(result.errors, isNotEmpty);
  });

  test('data class const has a const primary constructor and the members', () {
    var result = parseString(
      content: 'data class const P(final int x, {final String? y});',
      featureSet: _features(['raya-data-classes']),
      throwIfDiagnostics: false,
    );
    expect(result.errors, isEmpty);
    var cls = result.unit.declarations.single as ClassDeclaration;
    expect(cls.toSource(), startsWith('class const P(final int x, {final String? y})'));
    expect(cls.toSource(), contains('copyWith'));
  });

  test('a parameter that is not a final field is an expected-final error at it', () {
    const src = 'data class const P(final int x, var int y);';
    var result = parseString(
      content: src,
      featureSet: _features(['raya-data-classes']),
      throwIfDiagnostics: false,
    );
    expect(result.errors.map((e) => (e.offset, e.message)), [
      (src.indexOf('var'), "Expected to find 'final'."), // CFE: "Expected 'final' before this."
    ]);
    var cls = result.unit.declarations.single as ClassDeclaration;
    expect(cls.toSource(), isNot(contains('copyWith')));
  });
}
