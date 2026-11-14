# Splart patches

Every change Splart carries on top of upstream Dart is listed here. A sync
(`tool/splart_sync.sh <upstream-tag>`) runs every guarding test below and does
not move `splart/main` unless all of them pass. A patch without a guarding test
is not accepted.

Base: Dart `3.13.7` (`416e33b0`). Owner of the fork: SplitClub engine team.

| Id | Patch | Purpose | Owner | Files | Guarding test | Status |
|---|---|---|---|---|---|---|
| SP-001 | Branding and `splart` alias | README branding; `splart` runs `dart` | engine | `README.md`, `SPLART_PATCHES.md`, `sdk/bin/splart{,.bat}`, `sdk/BUILD.gn` (`copy_splart_alias`), `tool/` | `tool/splart_check_alias.sh <sdk>`: `splart --version` equals `dart --version` | in `splart/main` |
| SP-002 | `@pragma('sc:value')` value classes | Members always inlined; loop phis of instances split into per-field phis; a value that escapes is re-allocated where it escapes (classes with their own `==`). Semantics: `==` is always the class's own; `identical` on value instances is unspecified (as for numbers) | engine | `runtime/vm/compiler/backend/sc_value.{h,cc}` (new pass `ScValuePhiSplitting`, AOT; flags `--sc-value-phi-splitting`, `--sc-value-rematerialize`, `--trace-sc-value`), `runtime/vm/compiler/compiler_pass.{h,cc}`, `runtime/vm/compiler/compiler_sources.gni`, `runtime/vm/compiler/backend/inliner.cc` (`IsScValueMember`) | `runtime/tests/vm/dart/sc_value_phi_il_test.dart`, `runtime/tests/vm/dart/sc_value_semantics_test.dart`, `benchmarks/ScValue` (0 scavenges, escaping or not) | in `splart/main` (B3, #1097) |
| SP-003 | `--experimental-shared-data` on stable | Opt-in shared statics (`@pragma('vm:shared')`) and `dart:concurrent` on our stable builds; upstream FATALs outside dev/main | engine | `runtime/vm/flags.cc` (marked; `kSplartAllowSharedDataOnStable`) | `runtime/tests/vm/dart/sc_shared_data_stable_test.dart`, `tool/splart_bench_shared_data.dart` | in `splart/main` (#1100) |
| SP-004 | `data class` | `==`, `hashCode`, `toString`, `copyWith` from the primary constructor, behind `--enable-experiment=sc-data-classes`; desugared in the shared parser so CFE, VM/AOT and analyzer agree. `data class const Name(...)` gives it a `const` primary constructor; a parameter that isn't a `final` field is an expected-`final` error at that parameter | engine | `tools/experimental_features.yaml`, `pkg/_fe_analyzer_shared/lib/src/parser/sc_data_class.dart`, `parser_impl.dart` (marked); analyzer: a package that enables it in its own `analysis_options.yaml` has its files parsed with it when analyzed as a dependency (`pkg/analyzer/lib/src/dart/analysis/feature_set_provider.dart`, `experiments.dart`, marked) | `tool/splart_check_data_classes.sh` (every runtime test, JIT and AOT, analyzer; a data class used from another package), `tests/language/sc_data_classes/` (dartk, fasta, dart2analyzer; `const_data_class_error_test.dart` holds the static errors), `pkg/_fe_analyzer_shared/test/parser/sc_data_class_test.dart`, `pkg/analyzer/test/src/splart/sc_data_class_test.dart` | phase 1 in `splart/main` (#1065); `const` in `splart-3.13.7-2`; formatter (`dart_style` is out of tree) is phase 2 |
| SP-005 | Inline struct layout for `sc:value` classes | AOT: a field of value-class type in an ordinary class is stored inline (one unboxed slot per scalar field, nested classes flattened) behind a getter/setter that takes over the field's references; `StructList<C>` of a value class known at the call site stores the elements contiguously in C layout (natural alignment; `double` f64 or f32 with `@pragma('sc:f32')`, `int` i64, `bool` u8, `Float32x4`), with one index check per access and no per-element objects; its `bytes` go to native code by address and `StructList.fromBytes` wraps native memory. JIT, stock Dart and generic call sites keep objects (same values) | engine | `pkg/vm/lib/transformations/sc_struct.dart` (new), `pkg/vm/lib/kernel_front_end.dart` (marked); `StructList` itself is library code (`runtime/tests/vm/dart/sc_struct_list_lib.dart`, the monorepo's `packages/sc_struct`), found by `@pragma('sc:struct-list')` | `runtime/tests/vm/dart/sc_struct_list_test.dart` (layout, nesting, f32, bounds, FFI memory, JIT fallback), `sc_struct_list_il_test.dart` (no allocation, no bounds checks in a read-modify-write loop), `sc_value_inline_fields_test.dart` (constructors, initializers, super, dynamic, interfaces; no allocation storing into fields) | `splart/layout` (#1099); FFI by value is not done |

## Rules

- One patch = one or more commits whose subject starts with its id (`SP-002: …`),
  so a rebase conflict names the patch it belongs to.
- Prefer new files and new passes over edits to upstream code; keep edits to
  upstream files small and marked `// Splart (SP-nnn)`.
- Never break compatibility: stock Dart must still run any code written for
  Splart (pragmas are ignored there); language changes stay behind an
  experiment flag.
- Push only `splart/*` branches and `splart-*` tags to `origin` (private).
- In-tree patches reach `splart/main` only through `tool/splart_gate.sh` (build, patch
  guards, `vm/dart` JIT and AOT against `tool/splart_known_failures.txt`, monorepo
  pure-Dart packages), run on a `splart/release-*` branch; upstream syncs use
  `tool/splart_sync.sh`.
