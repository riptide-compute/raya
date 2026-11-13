# Splart SP-004: data classes (#1065)

Guarding tests for `data class`, enabled with `--enable-experiment=sc-data-classes`.

Design (builds on primary constructors, shipped in Dart 3.13):

```dart
data class Point(final int x, final int y, {final String? label});
```

- Fields and constructor come from the primary constructor (stock Dart).
- The `data` modifier synthesizes, unless the class declares them itself:
  - `operator ==`: same runtime type and every field `==`;
  - `hashCode`: `Object.hash` of the fields (`Object.hashAll` above 20);
  - `toString`: `Point(x: 1, y: 2, label: null)`;
  - `copyWith({Object? x = _absent, …})`: a parameter left out keeps the
    field, an explicit `null` clears a nullable field (the sentinel default
    tells the two apart); types are checked at the call through the
    parameter's declared type in the analyzer.
- Restrictions (compile-time errors): every field final; no `extends` of a
  non-data class with fields; not `abstract`, `mixin` or `enum`.

Work items, in order:
1. Parser: `data` as a built-in class modifier (like `sealed`), gated by the
   experiment (`pkg/_fe_analyzer_shared/lib/src/parser/`).
2. CFE: synthesize the four members in `SourceClassBuilder` (next to enum
   member synthesis); testcases in this folder with `.expect` files.
3. Analyzer: the modifier on `ClassDeclaration` and synthetic elements for
   the members (`pkg/analyzer/lib/src/summary2/`), so the IDE sees them.
4. Formatter: `pkg/dart_style` (vendored) keeps `data` in modifier order.
5. Migration proof: `packages/sc_aws` `AwsCredentials` off freezed; baseline
   build_runner cost 34–60 s cold, 1.1 s incremental, 276 generated lines.
