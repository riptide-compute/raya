#!/usr/bin/env bash
# SP-022 guarding test, card C6 (t_c8e60366): the formatter prints the `const`
# modifier of const functions (design: monorepo docs/engine/const-functions.md,
# D10). Runs `raya format` from this tree's source (pkg/dartdev, with the
# in-tree dart_style fork in third_party/pkg/dart_style) on the language
# corpus tests/language/raya_const_functions/ (and on any extra directories
# given), in tall style (the current language version) and in short style
# (--language-version=3.6):
#
#  - every file that parses formats without "Hit a bug in the formatter"
#    (the formatter's own check that no token was lost, `const` included);
#  - formatting the result again changes nothing (idempotent);
#  - every `const` keyword of the input is still in the output;
#  - a file with SYNTACTIC_ERROR markers is rejected with a parse error, not
#    a formatter bug;
#  - without --enable-experiment=raya-const-functions the corpus is rejected
#    with a parse error (D11: no silent rewrite by a formatter without the
#    flag).
# It also lists the corpus files that `raya format` would change (stable
# input is reported, not required: static-error markers pin columns).
#
# Then the dart_style suites (tall, short, DartFormatter API), whose new cases
# are test/tall/function/raya_const.unit, test/tall/function/raya_const_local.stmt,
# test/short/whitespace/raya_const_functions.unit and the "Raya const functions"
# group of test/dart_formatter_test.ray. Both format suites have one failure on
# main ("Benchmarks top_level", from the .dart -> .ray rename); the script
# requires that to be the only one.
#
# Usage: tool/raya_check_const_functions_format.sh <dart-sdk> [extra-dir...]
# <dart-sdk> is a Raya SDK's dart-sdk directory (its VM runs the source).
# .dart_tool/package_config.json must exist (see the raya-frontend skill).
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk> [extra-dir...]}"
shift
here="$(cd "$(dirname "$0")/.." && pwd)"
raya="$sdk/bin/raya"
cd "$here"
flag=--enable-experiment=raya-const-functions
work="$(mktemp -d "${TMPDIR:-/tmp}/raya_c6.XXXXXX")"
trap 'rm -rf "$work"' EXIT
fail=0

format() { "$raya" pkg/dartdev/bin/dartdev.ray format "$@"; }

mkdir -p "$work/in" "$work/bad"
for dir in tests/language/raya_const_functions "$@"; do
  for f in "$dir"/*.ray; do
    if grep -q SYNTACTIC_ERROR "$f"; then
      cp "$f" "$work/bad/"
    else
      cp "$f" "$work/in/"
    fi
  done
done
echo "corpus: $(ls "$work/in" | wc -l | tr -d ' ') files to format," \
  "$(ls "$work/bad" | wc -l | tr -d ' ') with syntactic errors"

for style in tall short; do
  args=("$flag")
  [[ $style == short ]] && args+=(--language-version=3.6)
  rm -rf "$work/$style" && cp -R "$work/in" "$work/$style"
  if ! format "${args[@]}" "$work/$style" > "$work/$style.log" 2>&1 ||
      grep -q "Hit a bug" "$work/$style.log"; then
    echo "FAIL ($style): formatting the corpus failed:"
    cat "$work/$style.log"
    fail=1
    continue
  fi
  if ! format "${args[@]}" --set-exit-if-changed -o none "$work/$style" \
      > "$work/$style.2.log" 2>&1; then
    echo "FAIL ($style): not idempotent:"
    cat "$work/$style.2.log"
    fail=1
  fi
  for f in "$work/in"/*.ray; do
    b="$(basename "$f")"
    before="$(grep -ow const "$f" | wc -l)"
    after="$(grep -ow const "$work/$style/$b" | wc -l)"
    if [[ $before != "$after" ]]; then
      echo "FAIL ($style): $b has $before 'const' before formatting, $after after"
      fail=1
    fi
    cmp -s "$f" "$work/$style/$b" || echo "  ($style) raya format changes $b"
  done
  echo "ok ($style): formatted and idempotent"
done

for f in "$work/bad"/*.ray; do
  [[ -e $f ]] || continue
  if format "$flag" -o none "$f" > "$work/bad.log" 2>&1 ||
      grep -q "Hit a bug" "$work/bad.log" ||
      ! grep -q "could not be parsed" "$work/bad.log"; then
    echo "FAIL: $(basename "$f") should be a parse error:"
    cat "$work/bad.log"
    fail=1
  fi
done
echo "ok: syntactic-error files are parse errors"

if format -o none "$work/in" > "$work/noflag.log" 2>&1 ||
    ! grep -q "raya-const-functions" "$work/noflag.log"; then
  echo "FAIL: without $flag the corpus should be a parse error"
  head -20 "$work/noflag.log"
  fail=1
else
  echo "ok: without the flag the corpus is a parse error"
fi

for suite in tall_format short_format dart_formatter; do
  log="$work/$suite.test.log"
  "$raya" "third_party/pkg/dart_style/test/${suite}_test.ray" > "$log" 2>&1 || true
  failed="$(grep -E '\[E\]$' "$log" | sed 's/^[^:]*: //' | sort -u |
    grep -v '^Benchmarks top_level \[E\]$' || true)"
  summary="$(grep -E '^\+[0-9]+.*(Some tests failed|All tests passed)' "$log" | tail -1)"
  if [[ -n $failed || -z $summary ]]; then
    echo "FAIL: dart_style $suite: ${summary:-no summary}"
    echo "$failed"
    fail=1
  else
    echo "ok: dart_style $suite: $summary (only the known Benchmarks top_level)"
  fi
done

exit $fail
