#!/usr/bin/env bash
# SP-005 web guard (#1099 VL5, VL6): on dart2wasm, dart2js and DDC,
# StructList<C> of a `@pragma('raya:value')` class stores C's fields inline in
# C layout, the bytes the VM stores; dart2wasm with the VM's _BytesStructList
# accessors, dart2js and DDC with int64 fields as two Uint32 words, lo/hi
# (runtime/tests/vm/dart/raya_struct_list_i64_js.ray, picked by the
# `raya.library.js_util` conditional import). On dart2wasm, value-class fields
# of ordinary classes are stored inline too (whole-program, #1099 D6). So:
#  - tests/web/raya_struct_list_test.ray passes on dart2wasm, dart2js, DDC
#    (node) and on the VM in AOT; the list bytes it dumps with ints up to
#    +-2^53 (`bytes:`) are the same on all four, and the dump with the int64
#    extremes (`bytes64:`) is the same on the VM and dart2wasm;
#  - tests/web/raya_value_inline_fields_test.ray passes on dart2wasm, and
#    dart2wasm's kernel before TFA has the inline slots.
# tools/test.py runs the same files on the web targets (tool/raya_gates.txt,
# SP-005 web lines, d8); this script needs only node, and adds the VM
# comparison.
#
# Usage: tool/raya_check_struct_list_web.sh <dart-sdk> [--from-source]
#   <dart-sdk>       a built SDK (its compilers and platform dills), e.g.
#                    xcodebuild/ReleaseARM64/dart-sdk.
#   --from-source    run dart2wasm, dart2js, DDC and the VM's gen_kernel from
#                    this checkout's pkg/ sources on <dart-sdk>'s VM, with
#                    <dart-sdk>'s platform dills, gen_snapshot and
#                    dartaotruntime (no build: proves a pkg/ change against a
#                    released SDK). Needs .dart_tool/package_config.json (run
#                    `raya tools/generate_package_config.ray` once).
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk> [--from-source]}"
# the AOT runtime and DDC snapshot: release names (tool/raya_package_sdk.py) or a build tree's upstream names
aotrt="$sdk/bin/rayaaotruntime"; [[ -e "$aotrt" || -e "$aotrt.exe" ]] || aotrt="$sdk/bin/dartaotruntime"
ddcsnap="$sdk/bin/snapshots/raya_devc_aot.snapshot"; [[ -e "$ddcsnap" ]] || ddcsnap="$sdk/bin/snapshots/dartdevc_aot.dart.snapshot"
sdk="$(cd "$sdk" && pwd)"
from_source=0
[[ "${2:-}" == --from-source ]] && from_source=1
here="$(cd "$(dirname "$0")/.." && pwd)"
# package_config.json needs a file URI for rootUri; under Git Bash on Windows "$here" is /c/..., not one.
here_uri="$here"
if command -v cygpath >/dev/null 2>&1; then here_uri="file:///$(cygpath -m "$here")"; fi
node="$(command -v node || true)"
[[ -n "$node" ]] || { echo "FAIL: node is not on PATH" >&2; exit 1; }
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/.dart_tool"
cat > "$work/.dart_tool/package_config.json" <<JSON
{"configVersion":2,"packages":[{"name":"expect","rootUri":"$here_uri/pkg/expect","packageUri":"lib/"}]}
JSON
pc="$work/.dart_tool/package_config.json"
internal="$sdk/lib/_internal"
# dart2wasm's platform: the release name (tool/raya_package_sdk.py) or a build tree's upstream name
wasm_platform="$internal/raya2wasm_platform.dill"; [[ -e "$wasm_platform" ]] || wasm_platform="$internal/dart2wasm_platform.dill"
raya="$sdk/bin/raya"
[[ -x "$raya" ]] || raya="$sdk/bin/dart"

# <out> <source> [options]; each fails (non-zero) on a compile-time error.
if [[ $from_source == 1 ]]; then
  src_pc="$here/.dart_tool/package_config.json"
  [[ -f "$src_pc" ]] || { echo "FAIL: no $src_pc (run: $raya tools/generate_package_config.ray)" >&2; exit 1; }
  run_src() { "$raya" --packages="$src_pc" "$@"; }
  dart2wasm() { local o="$1" f="$2"; shift 2; run_src "$here/pkg/dart2wasm/bin/dart2wasm.ray" \
    --platform="$wasm_platform" --wasm-opt="$sdk/bin/utils/wasm-opt" --packages="$pc" "$@" "$f" "$o"; }
  vm_aot() { # <out exe> <source>
    run_src "$here/pkg/vm/bin/gen_kernel.ray" --aot --platform="$internal/vm_platform_strong.dill" \
      --packages="$pc" -o "$1.dill" "$2"
    "$sdk/bin/utils/gen_snapshot" --snapshot-kind=app-aot-elf --elf="$1.aot" "$1.dill"
  }
  vm_run() { "$aotrt" "$1.aot"; }
  dart2js() { run_src "$here/pkg/compiler/lib/src/dart2js.ray" --platform-binaries="$internal/" \
    --libraries-spec="$sdk/lib/libraries.json" --packages="$pc" -o "$1" "$2"; }
  ddc_tool() { run_src "$here/pkg/dev_compiler/bin/dartdevc.ray" "$@"; }
  # A dart2wasm option, given to dart2wasm.ray directly.
  wasm_opt() { echo "$1"; }
  how="compilers from $here/pkg on $sdk"
else
  dart2wasm() { local o="$1" f="$2"; shift 2; "$raya" compile wasm --packages="$pc" "$@" -o "$o" "$f"; }
  vm_aot() { "$raya" compile exe --packages="$pc" -o "$1" "$2"; }
  vm_run() { "$1"; }
  dart2js() { "$raya" compile js --packages="$pc" -o "$1" "$2"; }
  ddc_tool() { "$aotrt" "$ddcsnap" "$@"; }
  # A dart2wasm option through `raya compile wasm`, which passes dart2wasm's own
  # options with --extra-compiler-option (-E); it has no flag of its own for them.
  wasm_opt() { echo "--extra-compiler-option=$1"; }
  how="$sdk"
fi
# DDC CommonJS modules, compiled from the checkout's root (the test imports
# ../../runtime/tests/vm/dart/...), so the module's export is its path.
ddc() { (cd "$here" && ddc_tool --modules=common --dart-sdk-summary="$internal/ddc_outline.dill" \
  --packages="$pc" -o "$1" "$2"); }
mkdir -p "$work/ddc"

cat > "$work/run_wasm.mjs" <<'JS'
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
const [mjs, wasm] = process.argv.slice(2);
const module = await import(pathToFileURL(mjs).href);
const compiled = await module.compile(readFileSync(wasm));
(await compiled.instantiate({})).invokeMain();
JS
# Runs a DDC module the way pkg/dev_compiler/tool/ddb does with node.
cat > "$work/run_ddc.cjs" <<'JS'
delete Object.prototype.__proto__;
Object.seal(Object.prototype);
const sdk = require('dart_sdk');
sdk.dart.global.self = sdk.dart.global;
const mod = require(require('path').resolve(process.argv[2]));
const lib = Object.values(mod).find((l) => l && typeof l.main == 'function');
try {
  sdk._isolate_helper.startRootIsolate(lib.main, []);
} catch (e) {
  sdk.core.print(sdk.dart.stackTrace(e));
  process.exit(1);
}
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
echo "   raya_struct_list_test: dart2js"
dart2js "$work/raya_struct_list_test.js" "$here/tests/web/raya_struct_list_test.ray" > "$work/dart2js.c.log" 2>&1 \
  || { cat "$work/dart2js.c.log" >&2; echo "FAIL: dart2js raya_struct_list_test" >&2; exit 1; }
"$node" "$work/raya_struct_list_test.js" > "$work/raya_struct_list_test.dart2js.out" 2>&1 \
  || { cat "$work/raya_struct_list_test.dart2js.out" >&2; echo "FAIL: raya_struct_list_test on dart2js" >&2; exit 1; }
echo "   raya_struct_list_test: DDC"
ddc_tool --modules common -o "$work/ddc/dart_sdk.js" --multi-root-scheme org-dartlang-sdk \
  --multi-root-output-path "$sdk" "$internal/ddc_platform.dill" > "$work/ddc_sdk.log" 2>&1 \
  || { cat "$work/ddc_sdk.log" >&2; echo "FAIL: DDC SDK modules" >&2; exit 1; }
ddc "$work/ddc/raya_struct_list_test.js" tests/web/raya_struct_list_test.ray > "$work/ddc.c.log" 2>&1 \
  || { cat "$work/ddc.c.log" >&2; echo "FAIL: DDC raya_struct_list_test" >&2; exit 1; }
NODE_PATH="$work/ddc" "$node" "$work/run_ddc.cjs" "$work/ddc/raya_struct_list_test.js" \
  > "$work/raya_struct_list_test.ddc.out" 2>&1 \
  || { cat "$work/raya_struct_list_test.ddc.out" >&2; echo "FAIL: raya_struct_list_test on DDC" >&2; exit 1; }
echo "   raya_struct_list_test: VM (AOT)"
vm_aot "$work/vm_struct_list" "$here/tests/web/raya_struct_list_test.ray" > "$work/vm.c.log" 2>&1 \
  || { cat "$work/vm.c.log" >&2; echo "FAIL: VM AOT compile of raya_struct_list_test" >&2; exit 1; }
vm_run "$work/vm_struct_list" > "$work/raya_struct_list_test.vm.out" 2>&1 \
  || { cat "$work/raya_struct_list_test.vm.out" >&2; echo "FAIL: raya_struct_list_test on the VM (AOT)" >&2; exit 1; }
for t in vm dart2wasm dart2js ddc; do
  grep -q '^raya_struct_list_test: ok$' "$work/raya_struct_list_test.$t.out" \
    || { cat "$work/raya_struct_list_test.$t.out" >&2; echo "FAIL: raya_struct_list_test on $t: no ok line" >&2; exit 1; }
done
# <line tag> <target>: the hex dump that target printed.
dump_of() { grep "^raya_struct_list_test $1: " "$work/raya_struct_list_test.$2.out" || true; }
vm_bytes="$(dump_of bytes vm)"
[[ -n "$vm_bytes" && "$vm_bytes" != *objects* ]] \
  || { echo "FAIL: a StructList is not stored inline on the VM: $vm_bytes" >&2; exit 1; }
for t in dart2wasm dart2js ddc; do
  if [[ "$(dump_of bytes $t)" != "$vm_bytes" ]]; then
    echo "FAIL: StructList bytes (ints up to 2^53) differ on $t" >&2
    echo "  VM:   $vm_bytes" >&2
    echo "  $t: $(dump_of bytes $t)" >&2
    exit 1
  fi
done
vm_bytes64="$(dump_of bytes64 vm)"
[[ -n "$vm_bytes64" && "$(dump_of bytes64 dart2wasm)" == "$vm_bytes64" ]] \
  || { echo "FAIL: StructList bytes with int64 extremes differ on dart2wasm (VM: $vm_bytes64)" >&2; exit 1; }
for t in dart2js ddc; do
  [[ -z "$(dump_of bytes64 $t)" ]] || { echo "FAIL: $t claims 64-bit ints" >&2; exit 1; }
done
hexdigits="${vm_bytes#raya_struct_list_test bytes: }"
hexdigits="${hexdigits// /}"
nbytes=$(( ${#hexdigits} / 2 ))

echo "   raya_value_inline_fields_test: dart2wasm, slots in the kernel before TFA"
run_wasm raya_value_inline_fields_test "$(wasm_opt --dump-kernel-before-tfa="$work/inline_fields.kernel.txt")"
for slot in '_sc$pos$x' '_sc$acc$z' '_sc$frame$origin$y' '_sc$frame$visible'; do
  grep -qF "field core::" "$work/inline_fields.kernel.txt" && grep -qF " $slot;" "$work/inline_fields.kernel.txt" \
    || { echo "FAIL: dart2wasm did not store Body's value fields inline (no $slot)" >&2; exit 1; }
done
echo "OK: StructList on dart2wasm, dart2js and DDC = VM AOT ($nbytes bytes with ints up to 2^53, identical on all four; int64 extremes identical on dart2wasm); inline fields on dart2wasm ($how)"
