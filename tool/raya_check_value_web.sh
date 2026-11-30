#!/usr/bin/env bash
# SP-002 web guard (#1099 VL2): `@pragma('raya:value')` classes have the VM's
# semantics on dart2js, DDC and dart2wasm. Every web target runs pkg/kernel's
# raya_value pass (field-wise ==/hashCode, identical() on values as ==, the B1
# checks), so:
#  - tests/web/raya_value_semantics_test.ray runs and passes on the VM (JIT),
#    dart2js, DDC and dart2wasm (node);
#  - every compile-time-error section of tests/web/raya_value_check_test.ray is
#    rejected by dart2js, DDC and dart2wasm with the VM's message, and the
#    valid program runs on all three.
# tools/test.py runs the same files (tool/raya_gates.txt, SP-002 web lines,
# d8); this script needs only node.
#
# Usage: tool/raya_check_value_web.sh <dart-sdk> [--from-source]
#   <dart-sdk>       a built SDK (its compilers and platform dills), e.g.
#                    xcodebuild/ReleaseARM64/dart-sdk.
#   --from-source    run dart2js, DDC and dart2wasm from this checkout's pkg/
#                    sources on <dart-sdk>'s VM, with <dart-sdk>'s platform
#                    dills (no build: proves a pkg/ change against a released
#                    SDK). Needs .dart_tool/package_config.json (run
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
mkdir -p "$work/.dart_tool" "$work/ddc"
cat > "$work/.dart_tool/package_config.json" <<JSON
{"configVersion":2,"packages":[{"name":"expect","rootUri":"$here_uri/pkg/expect","packageUri":"lib/"}]}
JSON
pc="$work/.dart_tool/package_config.json"
internal="$sdk/lib/_internal"
# dart2wasm's platform: the release name (tool/raya_package_sdk.py) or a build tree's upstream name
wasm_platform="$internal/raya2wasm_platform.dill"; [[ -e "$wasm_platform" ]] || wasm_platform="$internal/dart2wasm_platform.dill"
raya="$sdk/bin/raya"
[[ -x "$raya" ]] || raya="$sdk/bin/dart"

# Compilers: <out> <source>; each fails (non-zero) on a compile-time error.
if [[ $from_source == 1 ]]; then
  src_pc="$here/.dart_tool/package_config.json"
  [[ -f "$src_pc" ]] || { echo "FAIL: no $src_pc (run: $raya tools/generate_package_config.ray)" >&2; exit 1; }
  run_src() { "$raya" --packages="$src_pc" "$@"; }
  dart2js() { run_src "$here/pkg/compiler/lib/src/dart2js.ray" --platform-binaries="$internal/" \
    --libraries-spec="$sdk/lib/libraries.json" --packages="$pc" -o "$1" "$2"; }
  dart2wasm() { run_src "$here/pkg/dart2wasm/bin/dart2wasm.ray" --platform="$wasm_platform" \
    --wasm-opt="$sdk/bin/utils/wasm-opt" --packages="$pc" "$2" "$1"; }
  ddc_tool() { run_src "$here/pkg/dev_compiler/bin/dartdevc.ray" "$@"; }
  how="compilers from $here/pkg on $sdk"
else
  dart2js() { "$raya" compile js --packages="$pc" -o "$1" "$2"; }
  dart2wasm() { "$raya" compile wasm --packages="$pc" -o "$1" "$2"; }
  ddc_tool() { "$aotrt" "$ddcsnap" "$@"; }
  how="$sdk"
fi
# DDC CommonJS modules; run from $work so the module's export is its file name.
ddc() { (cd "$work" && ddc_tool --modules=common --dart-sdk-summary="$internal/ddc_outline.dill" \
  --packages="$pc" -o "$1" "$2"); }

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
echo "   DDC SDK modules (dart_sdk.js)"
ddc_tool --modules common -o "$work/ddc/dart_sdk.js" --multi-root-scheme org-dartlang-sdk \
  --multi-root-output-path "$sdk" "$internal/ddc_platform.dill" > "$work/ddc_sdk.log" 2>&1 \
  || { cat "$work/ddc_sdk.log" >&2; echo "FAIL: DDC SDK modules" >&2; exit 1; }

# Compiles <name>.ray with every web compiler; runs each output (and the VM) unless $2 == compile-only.
# Prints each target's output to $work/<name>.<target>.out.
run_all() {
  local name="$1" f="$work/$1.ray"
  "$raya" run --packages="$pc" "$f" > "$work/$name.vm.out" 2>&1 || { cat "$work/$name.vm.out" >&2; echo "FAIL: $name on the VM" >&2; exit 1; }
  dart2js "$work/$name.js" "$f" > "$work/$name.c.log" 2>&1 || { cat "$work/$name.c.log" >&2; echo "FAIL: dart2js $name" >&2; exit 1; }
  "$node" "$work/$name.js" > "$work/$name.dart2js.out" 2>&1 || { cat "$work/$name.dart2js.out" >&2; echo "FAIL: $name on dart2js" >&2; exit 1; }
  ddc "$work/ddc/$name.js" "$name.ray" > "$work/$name.c.log" 2>&1 || { cat "$work/$name.c.log" >&2; echo "FAIL: DDC $name" >&2; exit 1; }
  NODE_PATH="$work/ddc" "$node" "$work/run_ddc.cjs" "$work/ddc/$name.js" > "$work/$name.ddc.out" 2>&1 || { cat "$work/$name.ddc.out" >&2; echo "FAIL: $name on DDC" >&2; exit 1; }
  dart2wasm "$work/$name.wasm" "$f" > "$work/$name.c.log" 2>&1 || { cat "$work/$name.c.log" >&2; echo "FAIL: dart2wasm $name" >&2; exit 1; }
  "$node" "$work/run_wasm.mjs" "$work/$name.mjs" "$work/$name.wasm" > "$work/$name.dart2wasm.out" 2>&1 || { cat "$work/$name.dart2wasm.out" >&2; echo "FAIL: $name on dart2wasm" >&2; exit 1; }
}

echo "   raya_value_semantics_test: VM, dart2js, DDC, dart2wasm"
cp "$here/tests/web/raya_value_semantics_test.ray" "$work/"
run_all raya_value_semantics_test
for t in vm dart2js ddc dart2wasm; do
  grep -q '^raya_value_semantics_test: ok$' "$work/raya_value_semantics_test.$t.out" \
    || { cat "$work/raya_value_semantics_test.$t.out" >&2; echo "FAIL: raya_value_semantics_test on $t: no ok line" >&2; exit 1; }
done

# The multitest's sections and the VM's messages (raya_value_check_test.ray in runtime/tests/vm/dart).
check="$here/tests/web/raya_value_check_test.ray"
declare -a ids=(not_final generic extends extended mutable_field late_field list_field object_field nullable_simd only_equals)
message() {
  case "$1" in
    not_final) echo "must be a 'final class'" ;;
    generic) echo "can't have type parameters" ;;
    extends) echo "can only extend Object" ;;
    extended) echo "can't be extended (by 'D')" ;;
    mutable_field|late_field) echo "must be 'final' and not 'late'" ;;
    list_field) echo "has the type 'List<int>'" ;;
    object_field) echo "has the type 'Object'" ;;
    nullable_simd) echo "can't be a nullable SIMD value" ;;
    only_equals) echo "must declare both '==' and 'hashCode', or neither" ;;
  esac
}
found="$(grep -oE '//# [a-z_]+: compile-time error' "$check" | sed -E 's#//\# ([a-z_]+):.*#\1#' | sort | tr '\n' ' ')"
want="$(printf '%s\n' "${ids[@]}" | sort | tr '\n' ' ')"
[[ "$found" == "$want" ]] || { echo "FAIL: sections in $check: '$found', expected '$want'" >&2; exit 1; }

echo "   raya_value_check_test: valid program on VM, dart2js, DDC, dart2wasm"
grep -v '//# ' "$check" > "$work/raya_value_check_none.ray"
run_all raya_value_check_none
echo "   raya_value_check_test: ${#ids[@]} errors x dart2js, DDC, dart2wasm"
for id in "${ids[@]}"; do
  f="raya_value_check_$id.ray"
  # The program with only this section's line, as tools/test.py builds it.
  awk -v id="$id" 'index($0, "//# ") == 0 || index($0, "//# " id ":") > 0' "$check" > "$work/$f"
  msg="$(message "$id")"
  for c in dart2js ddc dart2wasm; do
    case $c in
      dart2js) out="$work/${id}.js"; set +e; dart2js "$out" "$work/$f" > "$work/$id.$c.log" 2>&1; rc=$?; set -e ;;
      ddc) set +e; ddc "$work/ddc/x_$id.js" "$f" > "$work/$id.$c.log" 2>&1; rc=$?; set -e ;;
      dart2wasm) set +e; dart2wasm "$work/${id}.wasm" "$work/$f" > "$work/$id.$c.log" 2>&1; rc=$?; set -e ;;
    esac
    if [[ $rc == 0 ]]; then
      echo "FAIL: $c accepted the '$id' value class" >&2; exit 1
    fi
    grep -qF -- "$msg" "$work/$id.$c.log" || { cat "$work/$id.$c.log" >&2; echo "FAIL: $c '$id': no \"$msg\"" >&2; exit 1; }
  done
done
echo "OK: raya:value semantics on dart2js, DDC and dart2wasm = VM; ${#ids[@]} B1 errors on each ($how)"
