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
# Card C2 (evaluator) adds the language corpus tests/language/raya_const_functions,
# with the front end from source (no engine build needed):
#  - fasta: every *_error_test.ray's [cfe] expectations, context messages
#    included (tool/raya_check_static_errors.ray: the test runner's own parser
#    and matcher);
#  - dartk: every runtime test compiled by the source front end, run on the VM;
#  - dartkp: compiled by the source gen_kernel --aot, then gen_snapshot and
#    dartaotruntime;
#  - dart2js: compiled by the source dart2js, run with node (web numbers);
#  - upstream's testcases/const_functions with the Raya flag (alone, with
#    const-functions, and with every top-level function marked const) compile
#    without a crash;
#  - --raya-const-steps sets the step budget (D5);
#  - the incremental test raya_const_function_value_follows_body: a constant
#    evaluates a const function whose library the backend already lowered, and
#    follows an edit of its body (D7).
# Card C3 adds scratch typed data, BigInt and StringBuffer to the corpus
# (typed_data_test, bigint_test, string_buffer_test under dartk, dartkp and
# dart2js; typed_data_error_test under fasta: the "can't return typed data"
# static error, values that leave, bad indexes with the const call stack,
# budget errors before a huge allocation or power).
# Later cards add dart2analyzer (C5) and `raya analyze`.
#
# Usage: tool/raya_check_const_functions.sh <dart-sdk>
# <dart-sdk> is a Raya SDK's dart-sdk directory whose parent holds
# vm_platform.dill and vm_platform_strong.dill (the front end's test suites
# look for the platform there).
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
# the AOT runtime and DDC snapshot: release names (tool/raya_package_sdk.py) or a build tree's upstream names
aotrt="$sdk/bin/rayaaotruntime"; [[ -e "$aotrt" || -e "$aotrt.exe" ]] || aotrt="$sdk/bin/dartaotruntime"
ddcsnap="$sdk/bin/snapshots/raya_devc_aot.snapshot"; [[ -e "$ddcsnap" ]] || ddcsnap="$sdk/bin/snapshots/dartdevc_aot.dart.snapshot"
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
  "incremental/raya_const_function_body_is_api..." \
  "incremental/raya_const_function_value_follows_body..."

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

# C2: the language corpus.
flag=--enable-experiment=raya-const-functions
lib="$sdk/lib/_internal"
corpus=tests/language/raya_const_functions
node="$(command -v node || true)"
fail() { echo "FAIL: $*" >&2; exit 1; }
n=0
for t in "$corpus"/*_test.ray; do
  name="$(basename "$t" .ray)"
  if [[ "$name" == *_error_test ]]; then
    "$raya" pkg/front_end/tool/compile.ray --platform="$platform" $flag \
      -o "$work/$name.dill" "$t" >"$work/$name.log" 2>&1 || true
    "$raya" tool/raya_check_static_errors.ray "$t" "$work/$name.log"
    continue
  fi
  # dartk
  started=$SECONDS
  "$raya" pkg/front_end/tool/compile.ray --platform="$platform" $flag \
    -o "$work/$name.dill" "$t" >"$work/$name.log" 2>&1
  ! grep -q "Error:" "$work/$name.log" || { cat "$work/$name.log" >&2; fail "$name (dartk compile)"; }
  # D5: hot_members_test's loops must not copy the collection on every
  # access (they took minutes to compile when they did).
  if [[ "$name" == hot_members_test && $((SECONDS - started)) -gt 60 ]]; then
    fail "$name took $((SECONDS - started)) s to compile (D5: a hot member copies the collection)"
  fi
  "$raya" run "$work/$name.dill" || fail "$name (dartk)"
  # dartkp
  "$raya" pkg/vm/bin/gen_kernel.ray --platform="$lib/vm_platform_product.dill" \
    --aot --tfa -Ddart.vm.product=true $flag -o "$work/$name.aot.dill" "$t" \
    || fail "$name (dartkp kernel)"
  # macOS 26 kills dartaotruntime (hardened runtime) when it runs code from an ELF snapshot's unsigned pages; a Mach-O
  # snapshot loads through dyld, as raya compile writes it there.
  if [[ "$(uname -s)" == Darwin ]]; then
    "$sdk/bin/utils/gen_snapshot" --snapshot-kind=app-aot-macho-dylib \
      --macho="$work/$name.so" "$work/$name.aot.dill" || fail "$name (dartkp snapshot)"
  else
    "$sdk/bin/utils/gen_snapshot" --snapshot-kind=app-aot-elf \
      --elf="$work/$name.so" "$work/$name.aot.dill" || fail "$name (dartkp snapshot)"
  fi
  "$aotrt" "$work/$name.so" || fail "$name (dartkp)"
  # dart2js
  "$raya" pkg/compiler/lib/src/dart2js.ray --libraries-spec="$sdk/lib/libraries.json" \
    --platform-binaries="$lib/" $flag -o "$work/$name.js" "$t" >"$work/$name.js.log" 2>&1 \
    || { cat "$work/$name.js.log" >&2; fail "$name (dart2js compile)"; }
  if [[ -n "$node" ]]; then "$node" "$work/$name.js" || fail "$name (dart2js)"; fi
  n=$((n + 1))
done
[[ $n -ge 11 ]] || fail "expected at least 11 runtime tests in $corpus, found $n"
for c3 in typed_data_test bigint_test string_buffer_test typed_data_error_test; do
  [[ -f "$corpus/$c3.ray" ]] || fail "C3 test $c3 is missing"
done

# D5: --raya-const-steps sets the budget.
"$raya" pkg/front_end/tool/compile.ray --platform="$platform" $flag --raya-const-steps=100 \
  -o "$work/steps.dill" "$corpus/loops_test.ray" >"$work/steps.log" 2>&1 || true
grep -q "took more than 100 steps" "$work/steps.log" || fail "--raya-const-steps=100 had no effect"

# Upstream's const_functions testcases: no crash with the Raya flag.
crashes=0
for src in pkg/front_end/testcases/const_functions/*.ray; do
  name="$(basename "$src" .ray)"
  # Every top-level function marked const, so the Raya evaluator runs them.
  sed -E '/^(const|class|void main|import|final|var|extension|enum|typedef|abstract|mixin|part|library|@|\/\/| |}|$)/!s/^/const /' \
    "$src" >"$work/${name}_marked.ray"
  for mode in raya both marked; do
    case $mode in
      raya) f="$src"; x=raya-const-functions ;;
      both) f="$src"; x=raya-const-functions,const-functions ;;
      marked) f="$work/${name}_marked.ray"; x=raya-const-functions ;;
    esac
    if ! "$raya" pkg/front_end/tool/compile.ray --platform="$platform" --enable-experiment=$x \
        --packages="$here/.dart_tool/package_config.json" \
        -o "$work/u.dill" "$f" >"$work/u.log" 2>&1 \
        || grep -q "^Unhandled exception:$\|^#0 \|Crash when compiling\|^Stack Overflow" "$work/u.log"; then
      echo "CRASH: $name ($mode)" >&2; sed -n 1,40p "$work/u.log" >&2
      crashes=$((crashes + 1))
    fi
  done
done
[[ $crashes -eq 0 ]] || fail "$crashes upstream const_functions compiles crashed"
web="dart2js with node"; [[ -n "$node" ]] || web="dart2js (compiled only: no node on PATH)"
echo "SP-022 (C2): all checks passed ($n runtime tests: dartk, dartkp, $web; fasta errors; upstream const_functions without a crash)"
echo "SP-022 (C3): scratch typed data, BigInt and StringBuffer passed (typed_data, bigint, string_buffer under dartk, dartkp, $web; typed_data_error under fasta)"
