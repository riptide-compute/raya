#!/usr/bin/env bash
# SP-026 guarding tests: hook-generated sources, the resolution part (C1 of
# monorepo docs/engine/hook-generated-sources.md). A package's `rayaGenerated`
# entry in package_config.json lists libraries a build hook wrote to
# .raya_tool/raya_generated/<package>/; package:<package>/<path> resolves there
# iff <path> is listed. These run the guarding tests from source with the SDK's
# VM: package_config (resolve, toPackageUri, packageOf, parse/write), pub
# (merges .raya_tool/raya_generated/index.json; unchanged without one), the
# analyzer (resolution, the package's language version and raya-data-classes),
# the analysis server (a rewritten generated library updates diagnostics, also
# when its folder is outside the analysis root), and the frontend_server
# (compile + incremental recompile of a generated library).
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
exit "$status"
