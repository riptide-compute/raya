#!/usr/bin/env bash
# SP-004 guarding test: every runtime test in tests/language/raya_data_classes
# (`data class`, `data class const`) compiles, runs (JIT and AOT) and analyzes
# cleanly with --enable-experiment=raya-data-classes, and is rejected without it.
# It also compiles with dart2js and dart2wasm (#1419: the synthesized members'
# offsets past the end of the file crashed their source maps), and runs the
# output with node when node is on PATH, for every test in $web_runs: content
# equality of collection fields and toJson/fromJson (SP-016) come from
# pkg/kernel's raya_data_class and raya_data_json transformations, which every
# target runs (t_1c5cb2b1), so the web gives the same results as the VM.
# The *_error_test.ray files are static-error tests, run by tools/test.py
# (fasta, dart2analyzer) from tool/raya_gate.sh.
# Usage: tool/raya_check_data_classes.sh <path-to-dart-sdk>
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
# the CLI: bin/dart in a build tree, bin/raya (native) in a release SDK
cli="$sdk/bin/dart"; [[ -e "$cli" || -e "$cli.exe" ]] || cli="$sdk/bin/raya"
here="$(cd "$(dirname "$0")/.." && pwd)"
# package_config.json needs a file URI for rootUri; under Git Bash on Windows "$here" is /c/..., not one.
here_uri="$here"
if command -v cygpath >/dev/null 2>&1; then here_uri="file:///$(cygpath -m "$here")"; fi
tests="$here/tests/language/raya_data_classes"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/.dart_tool"
# The tests import package:expect; give them a package config pointing at the SDK's copy.
cat > "$work/.dart_tool/package_config.json" <<JSON
{"configVersion":2,"packages":[{"name":"expect","rootUri":"$here_uri/pkg/expect","packageUri":"lib/"}]}
JSON
flag=--enable-experiment=raya-data-classes
# raya analyze reads experiments from analysis_options.yaml.
printf "analyzer:\n  enable-experiment:\n    - raya-data-classes\n" > "$work/analysis_options.yaml"
# Runs a dart2wasm module with node: <runner> <module>.mjs <module>.wasm
cat > "$work/run_wasm.mjs" <<'JS'
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
const [mjs, wasm] = process.argv.slice(2);
const module = await import(pathToFileURL(mjs).href);
const compiled = await module.compile(readFileSync(wasm));
(await compiled.instantiate({})).invokeMain();
JS
node="$(command -v node || true)"
web_runs=" const_data_class_test data_class_test equality_test json_test "
n=0
for t in "$tests"/*_test.ray; do
  [[ "$t" == *_error_test.ray ]] && continue
  name="$(basename "$t" .ray)"
  cp "$t" "$work/$name.ray"
  "$cli" run $flag "$work/$name.ray"
  "$cli" compile exe $flag "$work/$name.ray" -o "$work/$name.exe" >/dev/null
  "$work/$name.exe"
  "$cli" analyze --fatal-infos "$work/$name.ray"
  "$sdk/bin/raya" compile js $flag "$work/$name.ray" -o "$work/$name.js" >/dev/null
  "$sdk/bin/raya" compile wasm $flag "$work/$name.ray" -o "$work/$name.wasm" >/dev/null
  if [[ -n "$node" && "$web_runs" == *" $name "* ]]; then
    "$node" "$work/$name.js"
    "$node" "$work/run_wasm.mjs" "$work/$name.mjs" "$work/$name.wasm"
  fi
  if "$cli" run "$work/$name.ray" >/dev/null 2>&1; then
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
(cd "$work/xp/b" && "$cli" pub get --offline >/dev/null && "$cli" analyze --fatal-infos bin/b.ray \
  && "$cli" run $flag bin/b.ray)
[[ $n -ge 2 ]] || { echo "FAIL: expected at least 2 runtime tests in $tests, found $n" >&2; exit 1; }
web="dart2js, dart2wasm; run with node:${web_runs% }"
[[ -n "$node" ]] || web="dart2js, dart2wasm (compiled only: no node on PATH)"
echo "OK: data classes, $n tests (JIT, AOT, analyzer, $web; rejected without the flag), and across packages"
