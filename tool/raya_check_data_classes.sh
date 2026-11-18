#!/usr/bin/env bash
# SP-004 guarding test: every runtime test in tests/language/raya_data_classes
# (`data class`, `data class const`) compiles, runs (JIT and AOT) and analyzes
# cleanly with --enable-experiment=raya-data-classes, and is rejected without it.
# The *_error_test.ray files are static-error tests, run by tools/test.py
# (fasta, dart2analyzer) from tool/raya_gate.sh.
# Usage: tool/raya_check_data_classes.sh <path-to-dart-sdk>
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
here="$(cd "$(dirname "$0")/.." && pwd)"
tests="$here/tests/language/raya_data_classes"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/.dart_tool"
# The tests import package:expect; give them a package config pointing at the SDK's copy.
cat > "$work/.dart_tool/package_config.json" <<JSON
{"configVersion":2,"packages":[{"name":"expect","rootUri":"$here/pkg/expect","packageUri":"lib/"}]}
JSON
flag=--enable-experiment=raya-data-classes
# raya analyze reads experiments from analysis_options.yaml.
printf "analyzer:\n  enable-experiment:\n    - raya-data-classes\n" > "$work/analysis_options.yaml"
n=0
for t in "$tests"/*_test.ray; do
  [[ "$t" == *_error_test.ray ]] && continue
  name="$(basename "$t" .ray)"
  cp "$t" "$work/$name.ray"
  "$sdk/bin/dart" run $flag "$work/$name.ray"
  "$sdk/bin/dart" compile exe $flag "$work/$name.ray" -o "$work/$name.exe" >/dev/null
  "$work/$name.exe"
  "$sdk/bin/dart" analyze --fatal-infos "$work/$name.ray"
  if "$sdk/bin/dart" run "$work/$name.ray" >/dev/null 2>&1; then
    echo "FAIL: $name: data class accepted without the experiment flag" >&2
    exit 1
  fi
  n=$((n + 1))
done
# A data class in one package, used from another: both enable the experiment in their own analysis_options.yaml.
# The analyzer must parse the dependency's file with it too (it would otherwise see no copyWith).
mkdir -p "$work/xp/a/lib" "$work/xp/b/bin"
for p in a b; do printf "analyzer:\n  enable-experiment:\n    - raya-data-classes\n" > "$work/xp/$p/analysis_options.yaml"; done
printf 'name: a\nenvironment:\n  sdk: ^3.13.0\n' > "$work/xp/a/pubspec.yaml"
printf 'data class const P(final int x);\n' > "$work/xp/a/lib/a.ray"
printf 'name: b\nenvironment:\n  sdk: ^3.13.0\ndependencies:\n  a:\n    path: ../a\n' > "$work/xp/b/pubspec.yaml"
printf "import 'package:a/a.ray';\n\nvoid main() {\n  if (const P(1).copyWith(x: 2) != P(2)) throw 'copyWith';\n}\n" > "$work/xp/b/bin/b.ray"
(cd "$work/xp/b" && "$sdk/bin/dart" pub get --offline >/dev/null && "$sdk/bin/dart" analyze --fatal-infos bin/b.ray \
  && "$sdk/bin/dart" run $flag bin/b.ray)
[[ $n -ge 2 ]] || { echo "FAIL: expected at least 2 runtime tests in $tests, found $n" >&2; exit 1; }
echo "OK: data classes, $n tests (JIT, AOT, analyzer; rejected without the flag), and across packages"
