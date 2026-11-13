#!/usr/bin/env bash
# Rebases Splart's patches onto a new upstream Dart release and runs every gate.
# splart/main moves only when everything is green.
#
# Usage: tool/splart_sync.sh <upstream-tag>          e.g. tool/splart_sync.sh 3.14.0
#
# Environment:
#   SPLART_MONOREPO      SplitClub monorepo checkout whose Dart/Flutter suites run against the built SDK (required)
#   SPLART_FLUTTER_ROOT  a Flutter checkout used only for gates; its bin/cache/dart-sdk is replaced by the built SDK
#                        (optional; without it the Flutter suites are skipped and the run is not marked green)
#   SPLART_MAC_SDK       macOS SDK for the build (default: the 26.5 Command Line Tools SDK, readable by Dart's lld)
#   SPLART_PUSH=1        push splart/main and the release tag to origin when green (default: local only)
set -euo pipefail

tag="${1:?usage: $0 <upstream-tag>}"
root="$(git rev-parse --show-toplevel)"
cd "$root"
base="$(cat tool/splart_base)"
branch="upstream-sync/$tag"
mac_sdk="${SPLART_MAC_SDK:-/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk}"
log_dir="$root/../splart-sync-logs/$tag"
mkdir -p "$log_dir"
fail() { echo "SPLART SYNC FAILED: $*" >&2; echo "Branch $branch is left for a human; splart/main is unchanged." >&2; exit 1; }

[[ -z "$(git status --porcelain --untracked-files=no)" ]] || fail "working tree has changes"
git remote get-url upstream | grep -q 'dart-lang/sdk' || fail "remote 'upstream' is not dart-lang/sdk"

echo "== 1. fetch $tag and branch $branch from splart/main"
git fetch upstream "refs/tags/$tag:refs/tags/$tag"
git checkout -B "$branch" splart/main

echo "== 2. rebase our patches from $base onto $tag (rerere on)"
git config rerere.enabled true
git config rerere.autoupdate true
git rebase --onto "$tag" "$base" "$branch" || true
# rerere replays resolutions recorded on earlier syncs; keep going while it resolves every conflict.
while [[ -d "$(git rev-parse --git-path rebase-merge)" || -d "$(git rev-parse --git-path rebase-apply)" ]]; do
  unresolved="$(git diff --name-only --diff-filter=U)"
  [[ -z "$unresolved" ]] || fail "rebase conflicts rerere could not resolve: $(echo $unresolved)"
  git add -u
  GIT_EDITOR=true git rebase --continue || true
done

echo "== 3. gclient sync"
(cd "$root/.." && gclient sync -D --no-history) > "$log_dir/gclient.log" 2>&1 || fail "gclient sync (see $log_dir/gclient.log)"

echo "== 4. build create_sdk"
# The VM's SDK hash is generated once into version.cc and not refreshed by ninja after a commit; a stale one makes
# every kernel load fail with "Invalid SDK hash". Regenerate it for the rebased HEAD.
rm -f "$root"/xcodebuild/ReleaseARM64/gen/runtime/version.cc "$root"/out/ReleaseARM64/gen/runtime/version.cc
gn_args=()
[[ "$(uname)" == Darwin ]] && gn_args=(--gn-args="mac_sdk_path=\"$mac_sdk\"")
./tools/build.py --mode release --arch arm64 "${gn_args[@]}" create_sdk runtime > "$log_dir/build.log" 2>&1 \
  || fail "build (see $log_dir/build.log)"
out="$root/xcodebuild/ReleaseARM64"; [[ -d "$out" ]] || out="$root/out/ReleaseARM64"
sdk="$out/dart-sdk"

echo "== 5a. patch guarding tests"
tool/splart_check_alias.sh "$sdk" || fail "SP-001 guard"
while read -r id selector; do
  [[ -z "$id" || "$id" == \#* ]] && continue
  if ls tests/"${selector%%/*}" runtime/tests/"${selector%%/*}" >/dev/null 2>&1 && \
     find runtime/tests tests -path "*${selector#*/}*" -name '*_test.dart' 2>/dev/null | grep -q .; then
    python3 tools/test.py --mode release --arch arm64 --progress line "$selector" > "$log_dir/test-$id.log" 2>&1 \
      || fail "$id guarding suite $selector (see $log_dir/test-$id.log)"
  else
    echo "   $id: no tests for $selector yet (patch not landed)"
  fi
done < tool/splart_gates.txt

echo "== 5b. SDK suites for the touched areas"
python3 tools/test.py --mode release --arch arm64 --progress line vm/dart > "$log_dir/test-vm.log" 2>&1 \
  || fail "vm/dart suite (see $log_dir/test-vm.log)"

echo "== 5c. monorepo suites against the built SDK"
mono="${SPLART_MONOREPO:?set SPLART_MONOREPO to the SplitClub monorepo checkout}"
flutter_ok=0
for pub in "$mono"/packages/*/pubspec.yaml; do
  pkg="$(dirname "$pub")"
  [[ -d "$pkg/test" ]] || continue
  if grep -q 'sdk: flutter' "$pub"; then continue; fi
  echo "   dart test $(basename "$pkg")"
  (cd "$pkg" && "$sdk/bin/dart" pub get && "$sdk/bin/dart" test) > "$log_dir/mono-$(basename "$pkg").log" 2>&1 \
    || fail "monorepo package $(basename "$pkg") (see $log_dir/mono-$(basename "$pkg").log)"
done
if [[ -n "${SPLART_FLUTTER_ROOT:-}" ]]; then
  rsync -a --delete "$sdk/" "$SPLART_FLUTTER_ROOT/bin/cache/dart-sdk/"
  flutter="$SPLART_FLUTTER_ROOT/bin/flutter"
  for pub in "$mono"/apps/mobile/pubspec.yaml "$mono"/packages/*/pubspec.yaml; do
    pkg="$(dirname "$pub")"
    grep -q 'sdk: flutter' "$pub" && [[ -d "$pkg/test" ]] || continue
    echo "   flutter test $(basename "$pkg")"
    (cd "$pkg" && "$flutter" pub get && "$flutter" test) > "$log_dir/flutter-$(basename "$pkg").log" 2>&1 \
      || fail "flutter suite $(basename "$pkg") (see $log_dir/flutter-$(basename "$pkg").log)"
  done
  flutter_ok=1
fi
[[ $flutter_ok == 1 ]] || fail "Flutter suites skipped (set SPLART_FLUTTER_ROOT); not marking green"

echo "== 6. green: fast-forward splart/main and tag"
echo "$tag" > tool/splart_base
git commit -qm "SP-001: base $tag" tool/splart_base
git checkout splart/main
git merge --ff-only "$branch"
n=1; while git rev-parse -q --verify "refs/tags/splart-$tag-$n" >/dev/null; do n=$((n + 1)); done
git tag -a "splart-$tag-$n" -m "Splart $tag-$n"
echo "Tagged splart-$tag-$n"
if [[ "${SPLART_PUSH:-0}" == 1 ]]; then
  git remote get-url origin | grep -q 's7vcengineering/splart' || fail "origin is not the private Splart repo"
  git push origin splart/main "splart-$tag-$n"
fi
