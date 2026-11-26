#!/usr/bin/env bash
# SP-022 guarding test: const functions (#1070; design in the monorepo,
# docs/engine/const-functions.md).
#
# Card C1 (syntax, marker, body checks) runs the front end from source:
#  - the shared parser's unit test and the parser suite's raya_const_functions
#    folders (with and without the flag);
#  - the front end's testcases/raya_const_functions (every D2 placement error,
#    every D3 body error, the D6 pragma, calls still rejected with the "Try
#    making 'f' const." hint) and testcases/raya_const_functions_no_flag
#    (rejected without the flag), under strong, outline, modular and
#    textual_outline;
#  - the D7 incremental test (a const function's body is an outline change);
#  - a compile without --enable-experiment=raya-const-functions must fail
#    with the experiment message.
# Later cards add the language corpus (tests/language/raya_const_functions,
# fasta, dartk, dartkp, dart2analyzer), JIT and AOT runs and `raya analyze`.
#
# Usage: tool/raya_check_const_functions.sh <dart-sdk>
# <dart-sdk> is a Raya SDK's dart-sdk directory whose parent holds
# vm_platform.dill and vm_platform_strong.dill (the front end's test suites
# look for the platform there).
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
here="$(cd "$(dirname "$0")/.." && pwd)"
raya="$sdk/bin/raya"
cd "$here"

"$raya" pkg/_fe_analyzer_shared/test/parser/raya_const_functions_test.ray
"$raya" pkg/front_end/test/parser_suite.ray \
  "parser/raya_const_functions/..." "parser/raya_const_functions_no_flag/..."
for suite in strong outline modular textual_outline; do
  "$raya" "pkg/front_end/test/${suite}_suite.ray" \
    "$suite/raya_const_functions/..." "$suite/raya_const_functions_no_flag/..."
done
"$raya" pkg/front_end/test/incremental_suite.ray \
  "incremental/raya_const_function_body_is_api..."

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
platform="$sdk/lib/_internal/vm_platform_strong.dill"
src=pkg/front_end/testcases/raya_const_functions/placement.ray
"$raya" pkg/front_end/tool/compile.ray --platform="$platform" \
  --enable-experiment=raya-const-functions -o "$work/on.dill" "$src" \
  >"$work/on.log" 2>&1
if grep -q "Error:" "$work/on.log"; then
  echo "FAIL: errors with the experiment flag:" >&2
  cat "$work/on.log" >&2
  exit 1
fi
# compile.ray exits 0 with compile-time errors; look at what it reports.
"$raya" pkg/front_end/tool/compile.ray --platform="$platform" \
  -o "$work/off.dill" "$src" >"$work/off.log" 2>&1 || true
grep -q "requires the experimental 'raya-const-functions'" "$work/off.log" || {
  echo "FAIL: const functions accepted without the experiment flag:" >&2
  cat "$work/off.log" >&2
  exit 1
}
echo "SP-022 (C1): all checks passed"
