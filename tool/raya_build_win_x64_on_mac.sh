#!/usr/bin/env bash
# Cross-builds Raya's windows-x64 pieces on a Mac (arm64), into out/ReleaseX64Win:
#   raya_runtime.dll (+ raya_runtime.dll.lib), dartaotruntime_product.exe   (windows-x64, clang-cl + lld-link)
#   clang_arm64/gen_snapshot_product, clang_arm64/bootstrap_gen_kernel.exe   (macOS arm64 hosts that write windows-x64)
#   vm_platform_product.dill
# or, with the target create_sdk, the whole windows-x64 SDK in out/ReleaseX64Win/dart-sdk (bin/raya.exe, bin/dart.exe,
# the AOT tool snapshots, lib/), which then runs on Windows and can build Raya there (tools/build.ray, as on a Mac).
# The SDK's snapshots that need a training run (app-jit) are plain kernel snapshots here, since the x64 VM can't run
# on the build machine; the AOT ones (dartdev, analysis server, frontend server, dart2js, ...) are the same as a
# native build's, written by the Mac-hosted gen_snapshot.
# tools/gn.ray refuses a target OS other than the host's, so this calls gn directly. The Mac's clang bundle
# (buildtools/mac-arm64/clang: clang-cl, lld-link, llvm-ml64, llvm-rc and the x86_64-pc-windows-msvc runtime libs)
# compiles against an MSVC CRT + Windows SDK sysroot made by xwin (https://github.com/Jake-Shadle/xwin):
#   brew install xwin
#   xwin --accept-license --arch x86_64 splat --output <dir>        # ~800 MB
#
# Usage: XWIN=<dir> tool/raya_build_win_x64_on_mac.sh [ninja args and targets]   (run from anywhere)
#   default: -j8 and the targets listed at the end of this script.
#   whole SDK: XWIN=<dir> tool/raya_build_win_x64_on_mac.sh -j8 create_sdk
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out=out/ReleaseX64Win
cd "$root"
[[ "$(uname -s)-$(uname -m)" == "Darwin-arm64" ]] || { echo "this builds on a Mac (arm64) host" >&2; exit 1; }
xwin="${XWIN:?set XWIN to an xwin splat output (crt/ and sdk/)}"
[[ -d "$xwin/crt/include" && -d "$xwin/sdk/include/um" ]] || { echo "$xwin is not an xwin splat output" >&2; exit 1; }
sdk="${MAC_SDK_PATH:-/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk}"   # the bundled lld can't read 27.2
mkdir -p "$out"
cat > "$out/args.gn" <<ARGS
target_os = "win"
host_cpu = "arm64"
target_cpu = "x64"
dart_target_arch = "x64"
win_xwin_sysroot = "$xwin"
dart_use_compressed_pointers = false
dart_use_crashpad = false
dart_snapshot_kind = "kernel"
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
use_rbe = false
verify_sdk_hash = true
dart_version_git_info = true
mac_sdk_path = "$sdk"
ARGS
env="env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=$HOME"
$env buildtools/gn gen "$out" --script-executable="$root/tools/riptide-script"
rm -f "$out/gen/runtime/version.cc"   # the VM takes the SDK hash from version.cc at build time (docs/engine/raya.md)
if [[ $# -eq 0 ]]; then
  set -- -j8 raya_runtime dartaotruntime_product clang_arm64/gen_snapshot_product clang_arm64/bootstrap_gen_kernel.exe \
    vm_platform_product.dill
fi
exec nice -n 10 $env buildtools/ninja/ninja -C "$out" "$@"
