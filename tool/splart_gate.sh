#!/usr/bin/env bash
# Splart: the guard suite for in-tree patches (tool/splart_sync.sh steps 5a–5c,
# without the upstream rebase). Run on a candidate branch that merges patch
# branches into splart/main; fast-forwards splart/main only when green.
#
# Usage: tool/splart_gate.sh <release-tag>     e.g. tool/splart_gate.sh 3.13.7-1 (tags splart-3.13.7-1)
#   SPLART_MONOREPO   SplitClub monorepo checkout; its pure-Dart packages are tested (required)
#   SPLART_PUSH=1     push splart/main and the tag to origin when green
#   SPLART_TAG=0      fast-forward splart/main but don't tag (a patch landing between releases; the release flow tags)
#   SPLART_JOBS       ninja and tools/test.py parallelism (default: half the cores)
set -euo pipefail
tag="${1:?usage: $0 <release-tag>}"
root="$(cd "$(dirname "$0")/.." && pwd)"; cd "$root"
branch="$(git rev-parse --abbrev-ref HEAD)"
log_dir="$root/../splart-gate-logs/$tag"; mkdir -p "$log_dir"
jobs="${SPLART_JOBS:-$(( $(sysctl -n hw.ncpu 2>/dev/null || nproc) / 2 ))}"
fail() { echo "SPLART GATE FAILED: $*" >&2; echo "splart/main is unchanged." >&2; exit 1; }
[[ -z "$(git status --porcelain --untracked-files=no)" ]] || fail "uncommitted changes"
git merge-base --is-ancestor splart/main HEAD || fail "$branch does not contain splart/main"

echo "== build $branch @ $(git rev-parse --short HEAD)"
out="$root/xcodebuild/ReleaseARM64"
# The SDK hash: version.cc is regenerated per build, the snapshots' copy only
# when gn regenerates; refresh both for this HEAD or kernels fail to load.
rm -f "$out/gen/runtime/version.cc"; touch "$out/args.gn"
buildtools/ninja/ninja -j "$jobs" -C "$out" create_sdk runtime > "$log_dir/build.log" 2>&1 || fail "build (see $log_dir/build.log)"
sdk="$out/dart-sdk"

echo "== patch guards"
tool/splart_check_alias.sh "$sdk" > "$log_dir/guard-SP-001.log" 2>&1 || fail "SP-001 guard"
tool/splart_check_data_classes.sh "$sdk" > "$log_dir/guard-SP-004.log" 2>&1 || fail "SP-004 guard"
while read -r id selector; do
  [[ -z "$id" || "$id" == \#* ]] && continue
  # Language selectors: dartk runs them; fasta and dart2analyzer check the
  # static-error tests' expectations (dartk skips those). AOT is the guard's.
  for cfg in "-c dartk -r vm" "-c dartkp -r dart_precompiled" "-c fasta -r none" "-c dart2analyzer -r none"; do
    [[ "$selector" == language/* && "$cfg" == *dartkp* ]] && continue
    [[ "$selector" != language/* && ( "$cfg" == *fasta* || "$cfg" == *dart2analyzer* ) ]] && continue
    c="${cfg#-c }"; c="${c%% *}"
    python3 tools/test.py -m release -a arm64 -j "$jobs" $cfg --progress line "$selector" \
      > "$log_dir/test-$id-$c.log" 2>&1 || fail "$id $selector ($cfg)"
  done
done < tool/splart_gates.txt

echo "== SP-009 Splorbird: dynamic-modules build (xcodebuild/ReleaseARM64DM) and guard"
# iOS code push needs the interpreter (dart_dynamic_modules=true), which the main build leaves out. Same args as the
# main build otherwise; built once, then incremental.
dm="$root/xcodebuild/ReleaseARM64DM"
if [[ ! -f "$dm/args.gn" ]] || ! cmp -s <(sed 's/^dart_dynamic_modules = .*/dart_dynamic_modules = true/' "$out/args.gn") "$dm/args.gn"; then
  mkdir -p "$dm"; sed 's/^dart_dynamic_modules = .*/dart_dynamic_modules = true/' "$out/args.gn" > "$dm/args.gn"
  buildtools/gn gen "$dm" > "$log_dir/build-dm-gn.log" 2>&1 || fail "gn gen $dm (see $log_dir/build-dm-gn.log)"
fi
rm -f "$dm/gen/runtime/version.cc"; touch "$dm/args.gn"
buildtools/ninja/ninja -j "$jobs" -C "$dm" dart dartvm dartaotruntime_product gen_snapshot_product vm_platform.dill \
  gen/gen_kernel_aot.dart.snapshot gen/dart2bytecode.dart.snapshot > "$log_dir/build-dm.log" 2>&1 \
  || fail "dynamic-modules build (see $log_dir/build-dm.log)"
tool/splart_check_splorbird.sh "$dm" > "$log_dir/guard-SP-009.log" 2>&1 || fail "SP-009 guard (see $log_dir/guard-SP-009.log)"
# SP-010..SP-014: linker, patch-mode loader, instance methods, unboxed adapters, verifier, engine API.
tool/splart_check_splorbird_link.sh "$dm" > "$log_dir/guard-SP-010.log" 2>&1 \
  || fail "SP-010..014 guard (see $log_dir/guard-SP-010.log)"
cat "$log_dir/guard-SP-010.log" >> "$log_dir/guard-SP-009.log"
sed 's/^/   /' "$log_dir/guard-SP-009.log" | grep 'OK:'

echo "== vm/dart (JIT and AOT); only tool/splart_known_failures.txt may fail"
for cfg in "dartk vm" "dartkp dart_precompiled"; do
  set -- $cfg
  python3 tools/test.py -m release -a arm64 -j "$jobs" -c "$1" -r "$2" --progress line vm/dart > "$log_dir/vm-$1.log" 2>&1 || true
  grep -q "tests passed" "$log_dir/vm-$1.log" || fail "vm/dart $1 did not finish (see $log_dir/vm-$1.log)"
  unexpected="$({ grep '^FAILED:' "$log_dir/vm-$1.log" || true; } | awk '{print $NF}' | while read -r t; do
    grep -q "^$1 $t " tool/splart_known_failures.txt || echo "$t"; done)"
  [[ -z "$unexpected" ]] || fail "vm/dart $1: $(echo $unexpected)"
  echo "   $1: $(grep -o '[0-9]* tests passed.*' "$log_dir/vm-$1.log")"
done

echo "== monorepo pure-Dart packages"
mono="${SPLART_MONOREPO:?set SPLART_MONOREPO}"
# An APFS clone of packages/ with the other top-level entries symlinked (for tests that read repo files); the checkout
# itself is untouched. Splart (SP-001): the copy is a pub workspace of the monorepo's pure-Dart members
# (tool/splart_gate_workspace.py), so members that reach each other through the workspace resolve as in the monorepo.
# If that workspace doesn't resolve, each package resolves on its own with `resolution: workspace` dropped, as before.
copy="$(mktemp -d)/mono"; mkdir -p "$copy"; cp -c -R "$mono/packages" "$copy/"
for e in "$mono"/* "$mono"/.[!.]*; do
  case "$(basename "$e")" in packages|pubspec.yaml|pubspec.lock|.dart_tool|.git) continue ;; esac
  [ -e "$e" ] && ln -s "$e" "$copy/$(basename "$e")"
done
pkgs="$(python3 -I "$root/tool/splart_gate_workspace.py" "$mono" "$copy")"
if (cd "$copy" && "$sdk/bin/dart" pub get --no-example) > "$log_dir/mono-workspace.log" 2>&1; then
  for pkg in $pkgs; do
    (cd "$pkg" && "$sdk/bin/dart" test -j "$jobs") > "$log_dir/mono-$(basename "$pkg").log" 2>&1 \
      || fail "monorepo $(basename "$pkg")"
  done
else
  echo "   pure-Dart workspace didn't resolve (see $log_dir/mono-workspace.log); resolving packages one by one"
  for pkg in $pkgs; do
    sed -i '' '/^resolution: *workspace/d' "$pkg/pubspec.yaml"; rm -rf "$pkg/.dart_tool" "$pkg/pubspec.lock"
    (cd "$pkg" && "$sdk/bin/dart" pub get && "$sdk/bin/dart" test -j "$jobs") > "$log_dir/mono-$(basename "$pkg").log" 2>&1 \
      || fail "monorepo $(basename "$pkg")"
  done
fi
echo "   $(echo $pkgs | wc -w | tr -d ' ') packages"
rm -rf "$(dirname "$copy")"
# Flutter suites are not run here: SP-002/003 change only the standalone VM and
# SP-004 is behind an experiment flag. tool/splart_sync.sh runs them on syncs.

tagging="${SPLART_TAG:-1}"
echo "== green: fast-forward splart/main$([[ "$tagging" == 1 ]] && echo " and tag splart-$tag")"
git checkout -q splart/main && git merge -q --ff-only "$branch"
[[ "$tagging" == 1 ]] && git tag -a "splart-$tag" -m "Splart $tag"
if [[ "${SPLART_PUSH:-0}" == 1 ]]; then
  git remote get-url origin | grep -q 's7vcengineering/splart' || fail "origin is not the private Splart repo"
  git push -q origin splart/main $([[ "$tagging" == 1 ]] && echo "splart-$tag")
fi
echo "OK splart/main = $(git rev-parse --short HEAD)$([[ "$tagging" == 1 ]] && echo ", tag splart-$tag")"
