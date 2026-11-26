#!/usr/bin/env bash
# SP-022 guarding test, card C4 (t_67bb86ca): const functions in the analyzer
# (design: monorepo docs/engine/const-functions.md, D2, D3, D7, D9 step 1).
#
#  - pkg/analyzer/test/src/raya/raya_const_functions_test.ray: the `const`
#    modifier in the AST, the element flag from source and from a summary,
#    the body checks (D3), calls of const functions and getters in every
#    constant context (unknown values until C5), the "Try making 'f' const."
#    hint, the API signature and the analysis driver re-analyzing a library
#    whose const function changed in another library (D7), and a
#    dependency's own experiment;
#  - the language corpus tests/language/raya_const_functions/ under
#    dart2analyzer (static-error tests carry [analyzer] and [cfe] markers at
#    the same tokens with the same text; the other tests must analyze clean);
#  - every runtime test of the corpus analyzes with no diagnostic at all
#    (errors, warnings or infos) with the analyzer built from this tree;
#  - the body errors of the front end's testcase
#    pkg/front_end/testcases/raya_const_functions/body_error.ray are reported
#    by the analyzer at the same line and column with the same text.
#
# Usage: tool/raya_check_const_functions_analyzer.sh <dart-sdk>
# <dart-sdk> is a Raya SDK's dart-sdk directory. Without a build of this tree,
# dart2analyzer runs the analyzer from source with that SDK's VM: the script
# links xcodebuild/ReleaseARM64/dart-sdk and sdk/version (both gitignored)
# to it when they are missing.
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
here="$(cd "$(dirname "$0")/.." && pwd)"
raya="$sdk/bin/raya"
cd "$here"
corpus=tests/language/raya_const_functions

(cd pkg/analyzer && "$raya" test/src/raya/raya_const_functions_test.ray)

if [[ ! -x xcodebuild/ReleaseARM64/dart-sdk/bin/dart ]]; then
  mkdir -p xcodebuild/ReleaseARM64
  ln -sfn "$sdk" xcodebuild/ReleaseARM64/dart-sdk
fi
[[ -f sdk/version ]] || cp "$sdk/version" sdk/version
python3 tools/test.py -m release -a arm64 -c dart2analyzer -r none \
  --progress line language/raya_const_functions

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
analyze() {
  "$raya" --packages=.dart_tool/package_config.json \
    pkg/analyzer_cli/bin/analyzer.ray --dart-sdk="$sdk" \
    --enable-experiment=raya-const-functions --format=machine "$@" 2>&1 || true
}
for t in "$corpus"/*_test.ray; do
  [[ "$t" == *_error_test.ray ]] && continue
  out="$(analyze --packages=.dart_tool/package_config.json "$t")"
  if [[ -n "$out" ]]; then
    echo "FAIL: $t doesn't analyze clean:" >&2
    echo "$out" >&2
    exit 1
  fi
done

testcase=pkg/front_end/testcases/raya_const_functions/body_error.ray
analyze "$testcase" | grep '|RAYA_CONST_FUNCTION_\||raya_const_function_' |
  awk -F'|' '{print $5 ":" $6 ": " $8}' | sort >"$work/analyzer.txt"
grep -o 'body_error.ray:[0-9]*:[0-9]*: Error: .*' "$testcase.strong.expect" |
  sed 's/^body_error.ray://; s/ Error://' | sort -u >"$work/cfe.txt"
if ! diff "$work/cfe.txt" "$work/analyzer.txt"; then
  echo "FAIL: the analyzer and the front end disagree on $testcase (< CFE, > analyzer)" >&2
  exit 1
fi
echo "SP-022 (C4): all analyzer checks passed ($(wc -l <"$work/cfe.txt" | tr -d ' ') body errors identical to the front end)"
