#!/usr/bin/env bash
# SP-039 guarding test: an SDK from a build (the SDK in out/<cfg>/, which embedders such as Evelyn's engine use) has
# bin/'s release file names too, and `raya pub` points downloaded packages
# at names the running SDK has, so `raya test` loads its tests on a build's SDK as on a release.
#  - a build SDK (bin/dart present): bin/rayaaotruntime, bin/rayavm and bin/snapshots/<release name> for every
#    snapshot (frontend_server_aot.snapshot, raya_cli_aot.snapshot, ...) exist next to the upstream names (sdk/BUILD.gn
#    raya_release_names); a release SDK: the release names and no upstream name in bin/;
#  - sdkFileNameFor (pkg/raya_convert): the release name where the SDK has it or has neither name, the upstream name
#    where the SDK has only that, the release name without an SDK; the rewrite of a package's strings follows it;
#  - tool/raya_package_sdk.py --add-release-names: links every name, is idempotent, keeps a regular file; packaging a
#    build SDK that has the links gives a release layout with real files under the release names;
#  - with RAYA_CHECK_OFFLINE unset: `raya test` on a new package (package:test from pub.dev, a fresh pub cache).
# Usage: tool/raya_check_sdk_release_names.sh <sdk>     (a build tree's dart-sdk or a release raya-sdk)
set -euo pipefail
sdk="${1:?usage: $0 <sdk>}"
sdk="$(cd "$sdk" && pwd)"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
exe=""; [[ -e "$sdk/bin/raya.exe" || -e "$sdk/bin/dart.exe" ]] && exe=.exe
raya="$sdk/bin/raya$exe"; [[ -x "$raya" ]] || raya="$sdk/bin/dart$exe"
py="$(command -v python3 || command -v python)"
fail() { echo "FAIL: $*" >&2; exit 1; }
work="$(mktemp -d)"
trap 'rm -rf "${work:?}"' EXIT

# 1. The SDK's own layout.
release=0
[[ -e "$sdk/bin/dart$exe" ]] || release=1
for f in "bin/rayaaotruntime$exe" "bin/rayavm$exe" bin/snapshots/frontend_server_aot.snapshot \
         bin/snapshots/raya_cli_aot.snapshot; do
  [[ -e "$sdk/$f" ]] || fail "$sdk has no $f"
done
if [[ $release == 0 ]]; then
  for f in "$sdk"/bin/snapshots/*; do
    n="$(basename "$f")"
    r="$("$py" -c 'import sys; sys.path.insert(0, sys.argv[1]); import raya_package_sdk as p; print(p.raya_release_name(sys.argv[2]))' "$root/tool" "$n")"
    [[ -e "$sdk/bin/snapshots/$r" ]] || fail "build SDK has bin/snapshots/$n but not its release name $r"
  done
  cmp -s "$sdk/bin/dartaotruntime$exe" "$sdk/bin/rayaaotruntime$exe" || fail "bin/rayaaotruntime is not bin/dartaotruntime"
else
  bad="$(cd "$sdk/bin" && find . -iname '*dart*' | head -10)"
  [[ -z "$bad" ]] || fail "upstream names in the release SDK's bin/: $bad"
fi
echo "OK: the SDK's bin/ has the release names ($([[ $release == 1 ]] && echo release || echo build) layout)"

# 2. sdkFileNameFor and the package rewrite.
mk() { mkdir -p "$work/$1/bin/snapshots"; shift; for f in "$@"; do : > "$work/$f"; done; }
mk both both/bin/dartaotruntime both/bin/rayaaotruntime both/bin/snapshots/frontend_server_aot.dart.snapshot \
     both/bin/snapshots/frontend_server_aot.snapshot
mk release release/bin/rayaaotruntime.exe release/bin/snapshots/frontend_server_aot.snapshot
mk upstream upstream/bin/dartaotruntime upstream/bin/snapshots/frontend_server_aot.dart.snapshot
mk empty
convert="$root/pkg/raya_convert/lib/raya_convert.ray"
[[ $exe == .exe ]] && convert="/$(cygpath -m "$convert" 2>/dev/null || echo "$convert")"
cat > "$work/names.ray" <<RAYA
import 'raya:io';
import 'file://$convert';

void expect(String what, String got, String want) {
  if (got != want) {
    print('FAIL: \$what: got \$got, want \$want');
    exit(1);
  }
}

void main(List<String> args) {
  final w = args[0];
  const fs = 'frontend_server_aot.dart.snapshot';
  const rt = 'dartaotruntime';
  for (final (sdk, fsWant, rtWant) in [
    ('both', 'frontend_server_aot.snapshot', 'rayaaotruntime'),
    ('release', 'frontend_server_aot.snapshot', 'rayaaotruntime'),
    ('upstream', fs, rt),
    ('empty', 'frontend_server_aot.snapshot', 'rayaaotruntime'),
  ]) {
    expect('\$sdk \$fs', sdkFileNameFor(fs, sdkDir: '\$w/\$sdk'), fsWant);
    expect('\$sdk \$rt', sdkFileNameFor(rt, sdkDir: '\$w/\$sdk'), rtWant);
    expect('\$sdk dartaotruntime.exe', sdkFileNameFor('dartaotruntime.exe', sdkDir: '\$w/\$sdk'), '\$rtWant.exe');
  }
  expect('no SDK', sdkFileNameFor(fs), 'frontend_server_aot.snapshot');
  expect('raya_cli_aot', sdkFileNameFor('dartdev_aot.dart.snapshot'), 'raya_cli_aot.snapshot');
  const src = "final a = p.join(sdk, 'bin', 'snapshots', 'frontend_server_aot.dart.snapshot');\\n"
      "final b = p.join(sdk, 'bin', Platform.isWindows ? 'dartaotruntime.exe' : 'dartaotruntime');\\n";
  expect('rewrite, upstream SDK', convertSdkFileNames(src, sdkDir: '\$w/upstream'), src);
  expect('rewrite, release SDK', convertSdkFileNames(src, sdkDir: '\$w/release'),
      src.replaceAll('frontend_server_aot.dart.snapshot', 'frontend_server_aot.snapshot')
          .replaceAll('dartaotruntime', 'rayaaotruntime'));
  // A package directory, as pub converts it.
  final pkg = Directory('\$w/pkg/lib')..createSync(recursive: true);
  File('\${pkg.path}/a.dart').writeAsStringSync(src);
  convertDirectory('\$w/pkg', sdkDir: '\$w/upstream');
  expect('package, upstream SDK', File('\${pkg.path}/a.ray').readAsStringSync(), src);
  print('OK: sdkFileNameFor and the package rewrite');
}
RAYA
"$raya" run "$work/names.ray" "$work" || fail "sdkFileNameFor"

# 3. The build's links and packaging.
b="$work/build/dart-sdk"
mkdir -p "$b/bin/snapshots" "$b/lib/_internal"
for f in "dart$exe" "dartvm$exe" "dartaotruntime$exe" snapshots/frontend_server_aot.dart.snapshot \
         snapshots/dartdev_aot.dart.snapshot snapshots/dart2wasm_product.snapshot snapshots/gen_kernel_aot.dart.snapshot; do
  echo "$f" > "$b/bin/$f"
done
echo raya > "$b/bin/raya$exe"
echo keep > "$b/bin/snapshots/dds_aot.snapshot"
echo up > "$b/bin/snapshots/dds_aot.dart.snapshot"
"$py" "$root/tool/raya_package_sdk.py" --add-release-names "$b" --stamp "$work/stamp"
"$py" "$root/tool/raya_package_sdk.py" --add-release-names "$b"  # again: idempotent
[[ -f "$work/stamp" ]] || fail "--add-release-names wrote no stamp"
for pair in "rayavm$exe:dartvm$exe" "rayaaotruntime$exe:dartaotruntime$exe" \
            snapshots/frontend_server_aot.snapshot:snapshots/frontend_server_aot.dart.snapshot \
            snapshots/raya_cli_aot.snapshot:snapshots/dartdev_aot.dart.snapshot \
            snapshots/raya_to_wasm.snapshot:snapshots/dart2wasm_product.snapshot \
            snapshots/gen_kernel_aot.snapshot:snapshots/gen_kernel_aot.dart.snapshot; do
  cmp -s "$b/bin/${pair%%:*}" "$b/bin/${pair#*:}" || fail "--add-release-names: bin/${pair%%:*} is not bin/${pair#*:}"
done
if [[ $exe != .exe ]]; then  # (on Windows a file under a release name may be an older build's copy, so it is redone)
  [[ "$(cat "$b/bin/snapshots/dds_aot.snapshot")" == keep ]] || fail "--add-release-names replaced a regular file"
fi
"$py" "$root/tool/raya_package_sdk.py" "$b" "$work/stage" > /dev/null || fail "packaging a build SDK with the links"
s="$work/stage/raya-sdk"
for f in "rayavm$exe" "rayaaotruntime$exe" snapshots/frontend_server_aot.snapshot snapshots/raya_cli_aot.snapshot; do
  [[ -f "$s/bin/$f" && ! -L "$s/bin/$f" ]] || fail "release layout: bin/$f is not a file"
done
[[ "$(cat "$s/bin/snapshots/frontend_server_aot.snapshot")" == snapshots/frontend_server_aot.dart.snapshot ]] \
  || fail "release layout: frontend_server_aot.snapshot has the wrong content"
echo "OK: --add-release-names and packaging"

# 4. raya test on a new package, from pub.dev, with a fresh pub cache.
if [[ -z "${RAYA_CHECK_OFFLINE:-}" ]]; then
  p="$work/app"
  mkdir -p "$p/lib" "$p/test"
  printf 'name: app\nenvironment:\n  sdk: ^3.0.0\ndev_dependencies:\n  test: any\n' > "$p/pubspec.yaml"
  printf "import 'package:test/test.ray';\n\nvoid main() {\n  test('adds', () => expect(1 + 1, 2));\n}\n" \
    > "$p/test/app_test.ray"
  (cd "$p" && PUB_CACHE="$work/pub" "$raya" pub get > "$work/pub.log" 2>&1) || { cat "$work/pub.log" >&2; fail "raya pub get"; }
  out="$(cd "$p" && PUB_CACHE="$work/pub" "$raya" test 2>&1)" || { echo "$out" >&2; fail "raya test"; }
  echo "$out" | tail -1 | grep -q "All tests passed" || { echo "$out" >&2; fail "raya test: no 'All tests passed'"; }
  echo "OK: raya test on a new package"
fi
echo "OK: SP-039 SDK release names"
