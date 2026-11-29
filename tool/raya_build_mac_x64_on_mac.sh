#!/usr/bin/env bash
# Cross-builds Raya's macOS x64 (Intel Mac) parts on an Apple silicon Mac into out/ReleaseX64Mac: libraya_runtime.dylib
# (x86_64, what `raya compile shared` links), vm_platform_product.dill, and the Mac-hosted (arm64) tools that write
# macOS x64 AOT code: clang_arm64/gen_snapshot_product and clang_arm64/bootstrap_gen_kernel.exe.
# Same shape as tool/raya_build_linux_x64_on_mac.sh, but no sysroot is needed: the macOS SDK links x86_64 too.
# The x86_64 outputs run on an Intel Mac, or on this Mac under Rosetta 2 (no AVX-512 there).
#
# MAC_MIN (default 11.0) is the oldest macOS the x86_64 runtime loads on (LC_BUILD_VERSION minos): Intel Macs stay on
# old releases longer than Apple silicon ones, so it is lower than the arm64 build's 14.0.
#
# Usage: tool/raya_build_mac_x64_on_mac.sh [ninja args and targets]   (run from anywhere; builds in this checkout)
#   default: -j8 and the targets listed at the end of this script.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out=out/ReleaseX64Mac
cd "$root"
[[ "$(uname -s)-$(uname -m)" == "Darwin-arm64" ]] || { echo "this builds on a Mac (arm64) host" >&2; exit 1; }
sdk="${MAC_SDK_PATH:-/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk}"
mkdir -p "$out"
cat > "$out/args.gn" <<ARGS
target_os = "mac"
host_cpu = "arm64"
target_cpu = "x64"
dart_target_arch = "x64"
dart_use_compressed_pointers = false
dart_use_crashpad = false
dart_snapshot_kind = "app-jit"
is_debug = false
is_release = true
is_product = false
dart_debug = false
dart_runtime_mode = "develop"
exclude_kernel_service = false
is_clang = true
dart_vm_code_coverage = false
dart_dynamic_modules = false
is_asan = false
is_lsan = false
is_msan = false
is_tsan = false
is_ubsan = false
is_hwasan = false
is_qemu = false
dart_stripped_binary = "exe.stripped/dart"
dartvm_stripped_binary = "exe.stripped/dartvm"
dart_aotruntime_stripped_binary = "exe.stripped/dartaotruntime_product"
gen_snapshot_stripped_binary = "exe.stripped/gen_snapshot_product"
analyze_snapshot_binary = "exe.stripped/analyze_snapshot"
wasm_opt_stripped_binary = "exe.stripped/wasm-opt"
use_rbe = false
verify_sdk_hash = true
dart_version_git_info = true
codesigning_identity = "-"
mac_sdk_path = "$sdk"
mac_sdk_min = "${MAC_MIN:-11.0}"
ARGS
env="env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=$HOME"
$env buildtools/gn gen "$out" --script-executable="$root/tools/riptide-script"
rm -f "$out/gen/runtime/version.cc"   # the VM takes the SDK hash from version.cc at build time (docs/engine/raya.md)
if [[ $# -eq 0 ]]; then
  set -- -j8 raya_runtime dartaotruntime_product vm_platform_product.dill \
    clang_arm64/gen_snapshot_product clang_arm64/bootstrap_gen_kernel.exe
fi
exec nice -n 10 $env buildtools/ninja/ninja -C "$out" "$@"
