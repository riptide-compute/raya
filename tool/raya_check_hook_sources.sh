#!/usr/bin/env bash
# SP-026 guarding tests: hook-generated sources (monorepo
# docs/engine/hook-generated-sources.md). A build hook declares generated Raya
# libraries (package:raya_sources); hooks_runner's sources pass copies them to
# .raya_tool/raya_generated/<package>/ and lists them in the package's
# `rayaGenerated` entry in package_config.json; package:<package>/<path>
# resolves there iff <path> is listed.
#
# Resolution (C1), run from source with the SDK's VM: package_config (resolve,
# toPackageUri, packageOf, parse/write), pub (merges
# .raya_tool/raya_generated/index.json; unchanged without one), the analyzer
# (resolution, the package's language version and raya-data-classes), the
# analysis server (a rewritten generated library updates diagnostics, also
# when its folder is outside the analysis root), and the frontend_server
# (compile + incremental recompile of a generated library).
#
# The sources pass (C2), from source: the raya_sources extension (config,
# declaring, validator) and the hooks_runner pass end to end (no-change pass
# runs no hook and writes nothing; a changed input rewrites only its library;
# the index and package_config follow the set; collision error; failing hook
# keeps the last good files; native builds see buildRayaSources == false).
# Then the `raya` CLI end to end on a fresh workspace (pub get, analyze, run,
# compile exe, hooks sources [--watch]): this one runs the SDK's own dartdev
# and tools, so it needs an SDK built with SP-026 (it ships pkg/raya_sources);
# with an older SDK it is reported as SKIPPED, not passed.
# Usage: tool/raya_check_hook_sources.sh <path-to-dart-sdk>
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
here="$(cd "$(dirname "$0")/.." && pwd)"
raya="$sdk/bin/raya"
cd "$here"
# The SDK checkout's own workspace config (tools/generate_package_config.ray
# writes .dart_tool/package_config.json; gclient runhooks does too).
[[ -f .dart_tool/package_config.json ]] || "$raya" tools/generate_package_config.ray
status=0
run() {
  local dir="$1" test="$2"
  echo "== $dir/$test"
  # Run the test file directly (not `raya test`, which would resolve the
  # package's own pubspec instead of the checkout's workspace config).
  if (cd "$dir" && "$raya" "$test"); then
    echo "OK: $dir/$test"
  else
    echo "FAILED: $dir/$test"; status=1
  fi
}
run third_party/pkg/tools/pkgs/package_config test/raya_generated_test.ray
run third_party/pkg/pub test/raya_generated_test.ray
run pkg/analyzer test/src/raya/raya_generated_sources_test.ray
run pkg/analysis_server test/analysis/raya_generated_sources_test.ray
run pkg/frontend_server test/raya_generated_sources_test.ray
run third_party/pkg/native/pkgs/raya_sources test/raya_sources_test.ray
run third_party/pkg/native/pkgs/hooks_runner test/build_runner/raya_sources_test.ray
if [[ -d "$sdk/pkg/raya_sources" ]]; then
  run pkg/dartdev test/commands/raya_hook_sources_test.ray
else
  echo "SKIPPED: pkg/dartdev/test/commands/raya_hook_sources_test.ray ($sdk is not built with SP-026: no pkg/raya_sources)"
fi
exit "$status"
