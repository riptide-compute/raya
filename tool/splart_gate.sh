#!/usr/bin/env bash
# Splart: the guard suite for in-tree patches (tool/splart_sync.sh steps 5a–5c,
# without the upstream rebase). Run on a candidate branch that merges patch
# branches into splart/main; fast-forwards splart/main only when green.
#
# Usage: tool/splart_gate.sh <release-tag>     e.g. tool/splart_gate.sh 3.13.7-1 (tags splart-3.13.7-1)
#   SPLART_MONOREPO   SplitClub monorepo checkout; its pure-Dart packages are tested (required)
#   SPLART_PUSH=1     push splart/main and the tag to origin when green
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
# The monorepo is a pub workspace whose other members need Flutter, so each pure-Dart package resolves on its own, in
# an APFS clone of packages/ with `resolution: workspace` dropped (as tools/forks/engine_release.sh does); the other
# top-level entries are symlinked for tests that read repo files. The checkout itself is untouched.
copy="$(mktemp -d)/mono"; mkdir -p "$copy"; cp -c -R "$mono/packages" "$copy/"
for e in "$mono"/* "$mono"/.[!.]*; do
  case "$(basename "$e")" in packages|pubspec.yaml|pubspec.lock|.dart_tool|.git) continue ;; esac
  [ -e "$e" ] && ln -s "$e" "$copy/$(basename "$e")"
done
for pub in "$copy"/packages/*/pubspec.yaml; do
  pkg="$(dirname "$pub")"; [[ -d "$pkg/test" ]] || continue
  grep -q 'sdk: flutter' "$pub" && continue
  sed -i '' '/^resolution: *workspace/d' "$pub"; rm -rf "$pkg/.dart_tool" "$pkg/pubspec.lock"
  (cd "$pkg" && "$sdk/bin/dart" pub get && "$sdk/bin/dart" test -j "$jobs") > "$log_dir/mono-$(basename "$pkg").log" 2>&1 \
    || fail "monorepo $(basename "$pkg")"
done
rm -rf "$(dirname "$copy")"
# Flutter suites are not run here: SP-002/003 change only the standalone VM and
# SP-004 is behind an experiment flag. tool/splart_sync.sh runs them on syncs.

echo "== green: fast-forward splart/main and tag splart-$tag"
git checkout -q splart/main && git merge -q --ff-only "$branch"
git tag -a "splart-$tag" -m "Splart $tag"
if [[ "${SPLART_PUSH:-0}" == 1 ]]; then
  git remote get-url origin | grep -q 's7vcengineering/splart' || fail "origin is not the private Splart repo"
  git push -q origin splart/main "splart-$tag"
fi
echo "OK splart/main = $(git rev-parse --short HEAD), tag splart-$tag"
