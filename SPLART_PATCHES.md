# Splart patches

Every change Splart carries on top of upstream Dart is listed here. A sync
(`tool/splart_sync.sh <upstream-tag>`) runs every guarding test below and does
not move `splart/main` unless all of them pass. A patch without a guarding test
is not accepted.

Base: Dart `3.13.7` (`416e33b0`). Owner of the fork: SplitClub engine team.

| Id | Patch | Purpose | Owner | Files | Guarding test | Status |
|---|---|---|---|---|---|---|
| SP-001 | Branding and `splart` alias | README branding; `splart` runs `dart` | engine | `README.md`, `SPLART_PATCHES.md`, `sdk/bin/splart{,.bat}`, `sdk/BUILD.gn` (`copy_splart_alias`), `tool/` | `tool/splart_check_alias.sh <sdk>`: `splart --version` equals `dart --version` | in `splart/main` |
| SP-002 | `@pragma('sc:value')` value classes | Members always inlined; loop phis of instances split into per-field phis; a value that escapes is re-allocated where it escapes (classes with their own `==`). Semantics: `==` is always the class's own; `identical` on value instances is unspecified (as for numbers) | engine | `runtime/vm/compiler/backend/sc_value.{h,cc}` (new pass `ScValuePhiSplitting`, AOT; flags `--sc-value-phi-splitting`, `--sc-value-rematerialize`, `--trace-sc-value`), `runtime/vm/compiler/compiler_pass.{h,cc}`, `runtime/vm/compiler/compiler_sources.gni`, `runtime/vm/compiler/backend/inliner.cc` (`IsScValueMember`) | `runtime/tests/vm/dart/sc_value_phi_il_test.dart`, `runtime/tests/vm/dart/sc_value_semantics_test.dart`, `benchmarks/ScValue` (0 scavenges, escaping or not) | B3 on `splart/value-types` |
| SP-003 | `--experimental-shared-data` on stable | Opt-in shared statics between isolates on our stable builds | engine | `runtime/vm/flags.cc`, `runtime/vm/kernel_loader.cc` | `runtime/tests/vm/dart/sc_shared_data_stable_test.dart` | planned (#1100) |
| SP-004 | `data class` | Fields, constructor, `==`, `hashCode`, `toString`, `copyWith`, behind `--enable-experiment=sc-data-classes` | engine | `tools/experimental_features.yaml`, `pkg/front_end`, `pkg/analyzer`, `pkg/dart_style` | `pkg/front_end/testcases/sc_data_classes/`, analyzer tests | planned on `splart/data-classes` (#1065) |

## Rules

- One patch = one or more commits whose subject starts with its id (`SP-002: …`),
  so a rebase conflict names the patch it belongs to.
- Prefer new files and new passes over edits to upstream code; keep edits to
  upstream files small and marked `// Splart (SP-nnn)`.
- Never break compatibility: stock Dart must still run any code written for
  Splart (pragmas are ignored there); language changes stay behind an
  experiment flag.
- Push only `splart/*` branches and `splart-*` tags to `origin` (private).
