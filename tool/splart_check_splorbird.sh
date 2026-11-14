#!/usr/bin/env bash
# SP-009 (Splorbird, iOS code push) guard. Needs an out dir built with dart_dynamic_modules=true
# (tool/splart_gate.sh builds xcodebuild/ReleaseARM64DM).
#   1. tool/splorbird_guard: a release AOT-compiled with --splorbird-patchable-calls (Mach-O dylib, ad-hoc signed,
#      as on iOS no JIT and no unsigned executable memory), then the same release with a bytecode patch applied. Every
#      replaced function (recursion, tear-offs, callers inside the release library, exceptions and stack traces, GC,
#      callbacks into AOT, typed data edge cases, optional/named parameters, async, sync*) must print the patch's
#      result, and the unpatched release the release's.
#   2. The upstream dynamic-modules suite on the JIT VM of that out dir (covers the interpreter changes).
# Usage: tool/splart_check_splorbird.sh <out-dir>
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(cd "${1:?usage: $0 <out dir built with dart_dynamic_modules=true>}" && pwd)"
grep -q '^dart_dynamic_modules = true' "$OUT/args.gn" || { echo "FAIL: $OUT is not a dart_dynamic_modules build" >&2; exit 1; }
w="$(mktemp -d)"; trap 'rm -rf "$w"' EXIT
cp "$root"/tool/splorbird_guard/* "$w/"; cd "$w"; mkdir -p .dart_tool
cat > .dart_tool/package_config.json <<JSON
{"configVersion":2,"packages":[{"name":"dynamic_modules","rootUri":"file://$root/pkg/dynamic_modules","packageUri":"lib/","languageVersion":"3.5"}]}
JSON
gk=("$OUT/dartaotruntime_product" "$OUT/gen/gen_kernel_aot.dart.snapshot" --target vm --packages .dart_tool/package_config.json
    -Ddart.vm.product=true --no-embed-sources --platform "$OUT/vm_platform.dill" --dynamic-interface dynamic_interface.yaml)
"${gk[@]}" --aot -o aot.dill guard.dart
"${gk[@]}" --no-aot -o jit.dill guard.dart
"$OUT/gen_snapshot_product" --snapshot-kind=app-aot-macho-dylib --macho=guard.dylib --splorbird-patchable-calls aot.dill
codesign -f -s - guard.dylib 2>/dev/null
"$OUT/dartaotruntime_product" "$OUT/gen/dart2bytecode.dart.snapshot" --platform "$OUT/vm_platform.dill" --target vm \
  --packages .dart_tool/package_config.json -Ddart.vm.product=true --import-dill jit.dill \
  --validate dynamic_interface.yaml -o patch.bytecode guard_patch.dart
"$OUT/dartaotruntime_product" guard.dylib > release.txt
"$OUT/dartaotruntime_product" guard.dylib patch=patch.bytecode > patched.txt
diff -u release.expected release.txt
diff -u patched.expected patched.txt
echo "OK: Splorbird guard, release and patched outputs as expected ($(wc -c < patch.bytecode | tr -d ' ') byte patch)"
cd "$root"
# JIT: the suite's AOT mode maps ELF snapshots executable, which macOS kills unless they are signed.
mkdir -p "$w/dynmod"
"$OUT/dart" pkg/dynamic_modules/test/runner/main.dart -r jit -n splart-dynmod-jit --output-directory "$w/dynmod" \
  > "$w/dynmod.log" 2>&1 || { tail -40 "$w/dynmod.log" >&2; echo "FAIL: dynamic modules suite (jit)" >&2; exit 1; }
! grep -q 'Status\.' "$w/dynmod.log" || ! grep 'Status\.' "$w/dynmod.log" | grep -qv 'Status.pass' \
  || { grep 'Status\.' "$w/dynmod.log" | grep -v 'Status.pass' >&2; echo "FAIL: dynamic modules suite (jit)" >&2; exit 1; }
echo "OK: dynamic modules suite (jit): $(grep -c 'Status.pass' "$w/dynmod.log") tests passed"
