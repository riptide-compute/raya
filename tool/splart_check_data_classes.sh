#!/usr/bin/env bash
# SP-004 guarding test: `data class` compiles, runs (JIT and AOT) and analyzes
# cleanly with --enable-experiment=sc-data-classes, and is rejected without it.
# Usage: tool/splart_check_data_classes.sh <path-to-dart-sdk>
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
here="$(cd "$(dirname "$0")/.." && pwd)"
t="$here/tests/language/sc_data_classes/data_class_test.dart"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$t" "$work/main.dart"
mkdir -p "$work/lib"
# The test imports package:expect; give it a package config pointing at the SDK's copy.
cat > "$work/.dart_tool_pc.json" <<JSON
{"configVersion":2,"packages":[{"name":"expect","rootUri":"$here/pkg/expect","packageUri":"lib/"}]}
JSON
mkdir -p "$work/.dart_tool" && mv "$work/.dart_tool_pc.json" "$work/.dart_tool/package_config.json"
flag=--enable-experiment=sc-data-classes
# dart analyze reads experiments from analysis_options.yaml.
printf "analyzer:\n  enable-experiment:\n    - sc-data-classes\n" > "$work/analysis_options.yaml"
"$sdk/bin/dart" run $flag "$work/main.dart"
"$sdk/bin/dart" compile exe $flag "$work/main.dart" -o "$work/main.exe" >/dev/null
"$work/main.exe"
"$sdk/bin/dart" analyze --fatal-infos "$work/main.dart"
if "$sdk/bin/dart" run "$work/main.dart" >/dev/null 2>&1; then
  echo "FAIL: data class accepted without the experiment flag" >&2
  exit 1
fi
echo "OK: data classes (JIT, AOT, analyzer; rejected without the flag)"
