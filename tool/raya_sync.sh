#!/usr/bin/env bash
# Rebases Raya's patches onto a new upstream Dart release and runs every gate.
# main moves only when everything is green.
#
# Usage: tool/raya_sync.sh <upstream-tag>          e.g. tool/raya_sync.sh 3.14.0
#
# Environment:
#   RAYA_MONOREPO      an application repository whose suites run against the built SDK (optional)
#   RAYA_FLUTTER_ROOT  a Flutter checkout used only for gates; its bin/cache/dart-sdk is replaced by the built SDK
#                        (optional; without it the Flutter suites are skipped and the run is not marked green)
#   RAYA_MAC_SDK       macOS SDK for the build (default: the 26.5 Command Line Tools SDK, readable by Dart's lld)
#   RAYA_PUSH=1        push main and the release tag when green (default: local only)
#   RAYA_PUSH_REMOTE   the remote (name or URL) RAYA_PUSH=1 pushes to; required with RAYA_PUSH=1
set -euo pipefail

tag="${1:?usage: $0 <upstream-tag>}"
root="$(git rev-parse --show-toplevel)"
cd "$root"
base="$(cat tool/raya_base)"
branch="upstream-sync/$tag"
mac_sdk="${RAYA_MAC_SDK:-/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk}"
log_dir="$root/../raya-sync-logs/$tag"
mkdir -p "$log_dir"
fail() { echo "RAYA SYNC FAILED: $*" >&2; echo "Branch $branch is left for a human; main is unchanged." >&2; exit 1; }

[[ -z "$(git status --porcelain --untracked-files=no)" ]] || fail "working tree has changes"
git remote get-url upstream | grep -q 'dart-lang/sdk' || fail "remote 'upstream' is not dart-lang/sdk"

echo "== 1. fetch $tag and branch $branch from main"
git fetch upstream "refs/tags/$tag:refs/tags/$tag"
git checkout -B "$branch" main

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
"$root/tools/riptide" deps sync --root "$root/.." > "$log_dir/deps.log" 2>&1 || fail "riptide deps sync (see $log_dir/deps.log)"

echo "== 4. build create_sdk"
# The VM's SDK hash is generated once into version.cc and not refreshed by ninja after a commit; a stale one makes
# every kernel load fail with "Invalid SDK hash". Regenerate it for the rebased HEAD.
rm -f "$root"/xcodebuild/ReleaseARM64/gen/runtime/version.cc "$root"/out/ReleaseARM64/gen/runtime/version.cc
gn_args=()
[[ "$(uname)" == Darwin ]] && gn_args=(--gn-args="mac_sdk_path=\"$mac_sdk\"")
./tools/build --mode release --arch arm64 "${gn_args[@]}" create_sdk runtime > "$log_dir/build.log" 2>&1 \
  || fail "build (see $log_dir/build.log)"
out="$root/xcodebuild/ReleaseARM64"; [[ -d "$out" ]] || out="$root/out/ReleaseARM64"
sdk="$out/dart-sdk"

echo "== 5a. patch guarding tests"
tool/raya_check_alias.sh "$sdk" || fail "SP-001 guard"
tool/raya_check_raya2js.sh "$sdk" > "$log_dir/guard-SP-033.log" 2>&1 \
  || fail "SP-033 guard (see $log_dir/guard-SP-033.log)"
tool/raya_check_hook_sources.sh "$sdk" > "$log_dir/guard-SP-026.log" 2>&1 \
  || fail "SP-026 guard (see $log_dir/guard-SP-026.log)"
while read -r id selector opts; do
  [[ -z "$id" || "$id" == \#* ]] && continue
  # A suite lives in tests/<suite> or runtime/tests/<suite> (one of them, not both), and the selector's
  # pattern is a regex, as tools/test.py reads it: `ls a b` fails when either is missing and `find -path`
  # takes a glob, which together skipped every guard.
  suite="${selector%%/*}"
  # Optional tools/test.py options after the selector pick the configuration (`-c dart2js -r d8`).
  log="$log_dir/test-$id-$(echo "$selector $opts" | tr -c 'A-Za-z0-9_\n' '_').log"
  if [[ -d tests/$suite || -d runtime/tests/$suite ]] && \
     find tests/"$suite" runtime/tests/"$suite" -name '*_test.ray' 2>/dev/null | grep -Eq -- "${selector#*/}"; then
    # shellcheck disable=SC2086 # $opts is a list of options
    python3 tools/test.py --mode release --arch arm64 --progress line $opts "$selector" > "$log" 2>&1 \
      || fail "$id guarding suite $selector $opts (see $log)"
  else
    echo "   $id: no tests for $selector yet (patch not landed)"
  fi
done < tool/raya_gates.txt

echo "== 5b. SDK suites for the touched areas"
python3 tools/test.py --mode release --arch arm64 --progress line vm/dart > "$log_dir/test-vm.log" 2>&1 \
  || fail "vm/dart suite (see $log_dir/test-vm.log)"

echo "== 5c. monorepo suites against the built SDK"
mono="${RAYA_MONOREPO:?set RAYA_MONOREPO to an application repository}"
flutter_ok=0
for pub in "$mono"/packages/*/pubspec.yaml; do
  pkg="$(dirname "$pub")"
  [[ -d "$pkg/test" ]] || continue
  if grep -q 'sdk: flutter' "$pub"; then continue; fi
  echo "   raya test $(basename "$pkg")"
  (cd "$pkg" && "$sdk/bin/dart" pub get && "$sdk/bin/dart" test) > "$log_dir/mono-$(basename "$pkg").log" 2>&1 \
    || fail "monorepo package $(basename "$pkg") (see $log_dir/mono-$(basename "$pkg").log)"
done
if [[ -n "${RAYA_FLUTTER_ROOT:-}" ]]; then
  rsync -a --delete "$sdk/" "$RAYA_FLUTTER_ROOT/bin/cache/dart-sdk/"
  flutter="$RAYA_FLUTTER_ROOT/bin/flutter"
  for pub in "$mono"/apps/mobile/pubspec.yaml "$mono"/packages/*/pubspec.yaml; do
    pkg="$(dirname "$pub")"
    grep -q 'sdk: flutter' "$pub" && [[ -d "$pkg/test" ]] || continue
    echo "   flutter test $(basename "$pkg")"
    (cd "$pkg" && "$flutter" pub get && "$flutter" test) > "$log_dir/flutter-$(basename "$pkg").log" 2>&1 \
      || fail "flutter suite $(basename "$pkg") (see $log_dir/flutter-$(basename "$pkg").log)"
  done
  flutter_ok=1
fi
[[ $flutter_ok == 1 ]] || fail "Flutter suites skipped (set RAYA_FLUTTER_ROOT); not marking green"

echo "== 6. green: fast-forward main and tag"
echo "$tag" > tool/raya_base
git commit -qm "SP-001: base $tag" tool/raya_base
git checkout main
git merge --ff-only "$branch"
n=1; while git rev-parse -q --verify "refs/tags/raya-$tag-$n" >/dev/null; do n=$((n + 1)); done
git tag -a "raya-$tag-$n" -m "Raya $tag-$n"
echo "Tagged raya-$tag-$n"
if [[ "${RAYA_PUSH:-0}" == 1 ]]; then
  [[ -n "${RAYA_PUSH_REMOTE:-}" ]] || fail "RAYA_PUSH=1 needs RAYA_PUSH_REMOTE (the remote to push main and the tag to)"
  git push "$RAYA_PUSH_REMOTE" main "raya-$tag-$n"
fi
