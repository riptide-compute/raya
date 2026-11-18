# Raya SP-004: data classes (#1065)

`data class`, enabled with `--enable-experiment=raya-data-classes`. Builds on
primary constructors (Dart 3.13):

```dart
data class Point(final int x, final int y, {final String? label});
```

- Fields and constructor come from the primary constructor (stock Dart).
- `data` synthesizes, unless the class declares them itself:
  - `operator ==`: identical, or same runtime type and every field `==`;
  - `hashCode`: `Object.hash(runtimeType, fields…)` (`Object.hashAll` above 20);
  - `toString`: `Point(x: 1, y: 2, label: null)`;
  - `copyWith({Object? x = _rayaDataAbsent, …})`.
- copyWith semantics (the choice): a parameter left out keeps the field; an
  explicit `null` clears a nullable field (a private sentinel default tells
  the two apart, unlike freezed's generated subclass trick). Parameters are
  `Object?` and the value is cast to the field's type, so a wrong type is a
  `TypeError` at run time, not a compile error. Phase 2: typed parameters.

How (phase 1): the shared parser (`pkg/_fe_analyzer_shared/lib/src/parser/
raya_data_class.ray`, hooked in `parser_impl.ray`) rewrites the token stream
before the declaration is parsed, so the CFE, the VM/AOT compilers and the
analyzer all see an ordinary class with ordinary members; resolution,
diagnostics and IDE completion of `copyWith` work with no analyzer changes.
Synthesized tokens get offsets past the end of the file, unique per class
(the CFE matches members by name and offset while it builds). Once the
component is built, the CFE clamps them to the end of the file
(`pkg/front_end/lib/src/kernel/raya_data_class_offsets.ray`, gated by
`Target.rayaClampSyntheticOffsets`, #1419), so a diagnostic, stack trace or
source map entry inside a synthesized member points at the end of the file and
dart2js, dart2wasm and DDC accept every offset. The VM target opts out and
keeps the unique offsets (its AOT inliner sizes functions by their token
range).

On the web (dart2js, dart2wasm), content equality of collection fields and
`toJson`/`fromJson` are not there yet: both are pkg/vm transformations, so
`==` on a `List` field is identity and `toJson` throws.

Not supported in phase 1 (the declaration is left alone and `data` is a
syntax error): named primary constructors, a primary-constructor parameter
that isn't a `final` field, no primary constructor.

Formatter: dart_style parses through the analyzer, sees the expanded members,
its own output check fails ("formatter produced unexpected output") and it
leaves the file unchanged. Phase 2: teach dart_style the modifier.

Guarding tests:
- `tests/language/raya_data_classes/*_test.ray` (run by
  `tool/raya_check_data_classes.sh <sdk>`: JIT, AOT, `raya analyze`, compiled
  with dart2js and dart2wasm, `data_class_test` run on node, and rejected
  without the flag);
- `pkg/front_end/test/raya_data_class_offsets_test.ray` (every offset of a
  built data-class library is a valid location);
- `pkg/_fe_analyzer_shared/test/parser/raya_data_class_test.ray`;
- `pkg/analyzer/test/src/raya/raya_data_class_test.ray`.
