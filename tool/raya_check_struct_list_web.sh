#!/usr/bin/env bash
# SP-005 web guard (#1099 VL5): on dart2wasm, StructList<C> of a
# `@pragma('raya:value')` class stores C's fields inline with the VM's
# _BytesStructList accessors, and value-class fields of ordinary classes are
# stored inline (dart2wasm is whole-program, #1099 D6). So:
#  - tests/web/raya_struct_list_test.ray passes on dart2wasm (node) and on the
#    VM in AOT, and the list bytes it dumps are the same on both;
#  - tests/web/raya_value_inline_fields_test.ray passes on dart2wasm, and
#    dart2wasm's kernel before TFA has the inline slots.
# tools/test.py runs the same files on dart2wasm (tool/raya_gates.txt, SP-005
# web line, d8); this script needs only node, and adds the VM comparison.
#
# Usage: tool/raya_check_struct_list_web.sh <dart-sdk> [--from-source]
#   <dart-sdk>       a built SDK (its compilers and platform dills), e.g.
#                    xcodebuild/ReleaseARM64/dart-sdk.
#   --from-source    run dart2wasm and the VM's gen_kernel from this
#                    checkout's pkg/ sources on <dart-sdk>'s VM, with
#                    <dart-sdk>'s platform dills, gen_snapshot and
#                    dartaotruntime (no build: proves a pkg/ change against a
#                    released SDK). Needs .dart_tool/package_config.json (run
#                    `raya tools/generate_package_config.ray` once).
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk> [--from-source]}"
sdk="$(cd "$sdk" && pwd)"
from_source=0
[[ "${2:-}" == --from-source ]] && from_source=1
here="$(cd "$(dirname "$0")/.." && pwd)"
node="$(command -v node || true)"
[[ -n "$node" ]] || { echo "FAIL: node is not on PATH" >&2; exit 1; }
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/.dart_tool"
cat > "$work/.dart_tool/package_config.json" <<JSON
{"configVersion":2,"packages":[{"name":"expect","rootUri":"$here/pkg/expect","packageUri":"lib/"}]}
JSON
pc="$work/.dart_tool/package_config.json"
internal="$sdk/lib/_internal"
raya="$sdk/bin/raya"
[[ -x "$raya" ]] || raya="$sdk/bin/dart"

# <out> <source> [options]; each fails (non-zero) on a compile-time error.
if [[ $from_source == 1 ]]; then
  src_pc="$here/.dart_tool/package_config.json"
  [[ -f "$src_pc" ]] || { echo "FAIL: no $src_pc (run: $raya tools/generate_package_config.ray)" >&2; exit 1; }
  run_src() { "$raya" --packages="$src_pc" "$@"; }
  dart2wasm() { local o="$1" f="$2"; shift 2; run_src "$here/pkg/dart2wasm/bin/dart2wasm.ray" \
    --platform="$internal/dart2wasm_platform.dill" --wasm-opt="$sdk/bin/utils/wasm-opt" --packages="$pc" "$@" "$f" "$o"; }
  vm_aot() { # <out exe> <source>
    run_src "$here/pkg/vm/bin/gen_kernel.ray" --aot --platform="$internal/vm_platform_strong.dill" \
      --packages="$pc" -o "$1.dill" "$2"
    "$sdk/bin/utils/gen_snapshot" --snapshot-kind=app-aot-elf --elf="$1.aot" "$1.dill"
  }
  vm_run() { "$sdk/bin/dartaotruntime" "$1.aot"; }
  how="compilers from $here/pkg on $sdk"
else
  dart2wasm() { local o="$1" f="$2"; shift 2; "$raya" compile wasm --packages="$pc" "$@" -o "$o" "$f"; }
  vm_aot() { "$raya" compile exe --packages="$pc" -o "$1" "$2"; }
  vm_run() { "$1"; }
  how="$sdk"
fi

cat > "$work/run_wasm.mjs" <<'JS'
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
const [mjs, wasm] = process.argv.slice(2);
const module = await import(pathToFileURL(mjs).href);
const compiled = await module.compile(readFileSync(wasm));
(await compiled.instantiate({})).invokeMain();
JS

# <name> [dart2wasm options]: compiles tests/web/<name>.ray with dart2wasm and
# runs it; output in $work/<name>.dart2wasm.out, which must end in "<name>: ok".
run_wasm() {
  local name="$1"; shift
  local f="$here/tests/web/$name.ray"
  dart2wasm "$work/$name.wasm" "$f" "$@" > "$work/$name.c.log" 2>&1 \
    || { cat "$work/$name.c.log" >&2; echo "FAIL: dart2wasm $name" >&2; exit 1; }
  "$node" "$work/run_wasm.mjs" "$work/$name.mjs" "$work/$name.wasm" > "$work/$name.dart2wasm.out" 2>&1 \
    || { cat "$work/$name.dart2wasm.out" >&2; echo "FAIL: $name on dart2wasm" >&2; exit 1; }
  grep -q "^$name: ok\$" "$work/$name.dart2wasm.out" \
    || { cat "$work/$name.dart2wasm.out" >&2; echo "FAIL: $name on dart2wasm: no ok line" >&2; exit 1; }
}

echo "   raya_struct_list_test: dart2wasm"
run_wasm raya_struct_list_test
echo "   raya_struct_list_test: VM (AOT)"
vm_aot "$work/vm_struct_list" "$here/tests/web/raya_struct_list_test.ray" > "$work/vm.c.log" 2>&1 \
  || { cat "$work/vm.c.log" >&2; echo "FAIL: VM AOT compile of raya_struct_list_test" >&2; exit 1; }
vm_run "$work/vm_struct_list" > "$work/raya_struct_list_test.vm.out" 2>&1 \
  || { cat "$work/raya_struct_list_test.vm.out" >&2; echo "FAIL: raya_struct_list_test on the VM (AOT)" >&2; exit 1; }
grep -q '^raya_struct_list_test: ok$' "$work/raya_struct_list_test.vm.out" \
  || { cat "$work/raya_struct_list_test.vm.out" >&2; echo "FAIL: raya_struct_list_test on the VM: no ok line" >&2; exit 1; }
vm_bytes="$(grep '^raya_struct_list_test bytes: ' "$work/raya_struct_list_test.vm.out")"
wasm_bytes="$(grep '^raya_struct_list_test bytes: ' "$work/raya_struct_list_test.dart2wasm.out")"
[[ "$vm_bytes" != *objects* ]] || { echo "FAIL: a StructList is not stored inline on the VM: $vm_bytes" >&2; exit 1; }
if [[ "$vm_bytes" != "$wasm_bytes" ]]; then
  echo "FAIL: StructList bytes differ" >&2
  echo "  VM:        $vm_bytes" >&2
  echo "  dart2wasm: $wasm_bytes" >&2
  exit 1
fi
hexdigits="${vm_bytes#raya_struct_list_test bytes: }"
hexdigits="${hexdigits// /}"
nbytes=$(( ${#hexdigits} / 2 ))

echo "   raya_value_inline_fields_test: dart2wasm, slots in the kernel before TFA"
run_wasm raya_value_inline_fields_test --dump-kernel-before-tfa="$work/inline_fields.kernel.txt"
for slot in '_sc$pos$x' '_sc$acc$z' '_sc$frame$origin$y' '_sc$frame$visible'; do
  grep -qF "field core::" "$work/inline_fields.kernel.txt" && grep -qF " $slot;" "$work/inline_fields.kernel.txt" \
    || { echo "FAIL: dart2wasm did not store Body's value fields inline (no $slot)" >&2; exit 1; }
done
echo "OK: StructList on dart2wasm = VM AOT ($nbytes bytes, identical); inline fields on dart2wasm ($how)"
