// Splart (SP-004): the analyzer sees a `data class`'s synthesized members, so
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
      featureSet: _features(['sc-data-classes']),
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
}
