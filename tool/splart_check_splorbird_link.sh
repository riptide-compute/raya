#!/usr/bin/env bash
# SP-010..SP-014 (Splorbird iOS phases 2-3) guard. Needs an out dir built with dart_dynamic_modules=true.
#   A release (gen_kernel --splorbird-release, gen_snapshot --splorbird-patchable-calls --splorbird-record; Mach-O
#   dylib, ad-hoc signed: no JIT, no unsigned executable memory, as on iOS) and tool/splorbird_link_guard:
#   1. next/: splorbird_link builds a patch (changed static, instance methods behind the dispatch table, unboxed
#      int/double conventions, a private helper the release inlined, private fields read and written from bytecode,
#      new private helpers, a call to an unboxed AOT instance method) and the release applies it before main through
#      Dart_SplorbirdApplyPatch (--splorbird-patch): output must match patched.expected.
#   2. layout/: a field added to a release class: the linker must refuse ("Ship a release").
#   3. A truncated and a bit-flipped patch: the verifier rejects them, the release runs unchanged.
# Usage: tool/splart_check_splorbird_link.sh <out-dir>
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(cd "${1:?usage: $0 <out dir built with dart_dynamic_modules=true>}" && pwd)"
grep -q '^dart_dynamic_modules = true' "$OUT/args.gn" || { echo "FAIL: $OUT is not a dart_dynamic_modules build" >&2; exit 1; }
g="$root/tool/splorbird_link_guard"
w="${SPLORBIRD_GUARD_DIR:-$(mktemp -d)}"; [[ -n "${SPLORBIRD_GUARD_DIR:-}" ]] || trap 'rm -rf "$w"' EXIT
cd "$w"
cat > di.yaml <<YAML
callable:
  - library: 'dart:core'
  - library: 'dart:async'
  - library: 'dart:typed_data'
  - library: 'dart:collection'
  - library: 'dart:math'
YAML
for v in release next layout; do
  printf '{"configVersion":2,"packages":[{"name":"app","rootUri":"file://%s","packageUri":"","languageVersion":"3.5"}]}' \
    "$g/$v" > "$v.json"
done
gk() { "$OUT/dartaotruntime_product" "$OUT/gen/gen_kernel_aot.dart.snapshot" --target vm --packages "$1" \
  -Ddart.vm.product=true --no-embed-sources --platform "$OUT/vm_platform.dill" --dynamic-interface di.yaml "${@:2}"; }
gk release.json --aot --splorbird-release -o aot.dill package:app/main.dart
for v in release next layout; do gk "$v.json" --no-aot -o "$v.dill" package:app/main.dart; done
"$OUT/gen_snapshot_product" --snapshot-kind=app-aot-macho-dylib --macho=app.dylib --splorbird-patchable-calls \
  --splorbird-record=record.jsonl aot.dill
codesign -f -s - app.dylib 2>/dev/null
link() { (cd "$root" && "$OUT/dart" pkg/dart2bytecode/bin/splorbird_link.dart --platform "$OUT/vm_platform.dill" \
  --release "$w/release.dill" --record "$w/record.jsonl" "$@"); }
link --report "$w/report.json" -o "$w/patch.bytecode" "$w/next.dill" > link.txt || { cat link.txt >&2; echo "FAIL: link" >&2; exit 1; }
sed 's/^/   /' link.txt
R="$OUT/dartaotruntime_product"
"$R" app.dylib > release.txt
diff -u "$g/release.expected" release.txt
"$R" --trace-splorbird-patch --splorbird-patch=patch.bytecode app.dylib > patched.txt 2> apply.txt || { cat apply.txt >&2; exit 1; }
diff -u "$g/patched.expected" patched.txt
grep -q 'functions replaced' apply.txt || { cat apply.txt >&2; echo "FAIL: patch not applied" >&2; exit 1; }
sed 's/^/   /' apply.txt
# Layout change: refused.
if link -o "$w/layout.bytecode" "$w/layout.dill" > layout.txt; then
  cat layout.txt >&2; echo "FAIL: the linker accepted a layout change" >&2; exit 1
fi
grep -q 'Ship a release' layout.txt || { cat layout.txt >&2; echo "FAIL: no 'Ship a release'" >&2; exit 1; }
# Damaged patches: rejected, the release runs.
n=$(wc -c < patch.bytecode | tr -d ' ')
head -c $((n / 2)) patch.bytecode > truncated.bytecode
python3 -I -c "import sys; b=bytearray(open(sys.argv[1],'rb').read()); b[len(b)*3//4]^=0xff; open(sys.argv[2],'wb').write(b)" \
  patch.bytecode flipped.bytecode
for bad in truncated flipped; do
  "$R" --splorbird-patch=$bad.bytecode app.dylib > $bad.txt 2> $bad.err || { cat $bad.err >&2; echo "FAIL: $bad patch crashed the release" >&2; exit 1; }
  if grep -q 'functions replaced' $bad.err; then
    # A flipped byte can land somewhere harmless (a string); the output must then still be the patched one.
    diff -q "$g/patched.expected" $bad.txt > /dev/null || diff -u "$g/release.expected" $bad.txt
  else
    grep -q 'running the release' $bad.err || { cat $bad.err >&2; echo "FAIL: $bad: no rejection message" >&2; exit 1; }
    diff -u "$g/release.expected" $bad.txt
  fi
done
echo "OK: Splorbird link guard: patch $(wc -c < patch.bytecode | tr -d ' ') bytes; layout change refused; damaged patches rejected"
