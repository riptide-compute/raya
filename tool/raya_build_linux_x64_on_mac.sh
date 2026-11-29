#!/usr/bin/env bash
# Cross-builds Raya's linux-x64 VM tools on a Mac (arm64) into out/ReleaseX64Linux: the VM, the AOT runtime,
# gen_snapshot (+ _product), libraya_runtime.so (what `raya compile shared` links), vm_platform(_product).dill,
# vm_outline.dill, libffi_test_functions.so, and the Mac-hosted tools that write linux-x64 AOT code
# (clang_arm64/gen_snapshot_product, clang_arm64/bootstrap_gen_kernel.exe).
# tools/gn.ray refuses a target OS other than the host's, so this calls gn directly. The Mac's clang
# (buildtools/mac-arm64/clang) compiles for x86_64-linux-gnu against buildtools/sysroot/linux (glibc 2.17) and links
# with lld (the build/ changes this needs came in the same change). The x64 binaries can't run on the Mac: run them
# in a linux/amd64 container or on an x64 Linux host.
#
# Needs a synced checkout plus buildtools/sysroot/linux, which DEPS only fetches on Linux hosts, so unpack it by hand
# from the CIPD package fuchsia/third_party/sysroot/linux (the version DEPS pins):
#   mkdir -p buildtools/sysroot/linux && tar xf <that package>.tar -C buildtools/sysroot/linux
#
# Usage: tool/raya_build_linux_x64_on_mac.sh [ninja args and targets]   (run from anywhere; builds in this checkout)
#   default: -j8 and the targets listed at the end of this script.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out=out/ReleaseX64Linux
cd "$root"
[[ "$(uname -s)-$(uname -m)" == "Darwin-arm64" ]] || { echo "this builds on a Mac (arm64) host" >&2; exit 1; }
[[ -f buildtools/sysroot/linux/.versions/sysroot.cipd_version ]] || { echo "no buildtools/sysroot/linux (see the header)" >&2; exit 1; }
sdk="${MAC_SDK_PATH:-/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk}"   # the bundled lld can't read 27.2
mkdir -p "$out"
cat > "$out/args.gn" <<EOF
target_os = "linux"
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
dart_sysroot = "debian"
mac_sdk_path = "$sdk"
EOF
env="env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=$HOME"
$env buildtools/gn gen "$out" --script-executable="$root/tools/riptide-script"
rm -f "$out/gen/runtime/version.cc"   # the VM takes the SDK hash from version.cc at build time (docs/engine/raya.md)
if [[ $# -eq 0 ]]; then
  set -- -j8 dartvm dartaotruntime gen_snapshot dartaotruntime_product gen_snapshot_product libffi_test_functions.so \
    vm_platform.dill vm_outline.dill raya_runtime vm_platform_product.dill \
    clang_arm64/gen_snapshot_product clang_arm64/bootstrap_gen_kernel.exe
fi
exec nice -n 10 $env buildtools/ninja/ninja -C "$out" "$@"
