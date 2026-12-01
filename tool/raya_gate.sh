#!/usr/bin/env bash
# Raya: the guard suite for in-tree patches (tool/raya_sync.sh steps 5a–5c,
# without the upstream rebase). Run on a candidate branch that merges patch
# branches into main; fast-forwards main only when green.
#
# Usage: tool/raya_gate.sh <release-tag>     e.g. tool/raya_gate.sh 3.13.7-1 (tags raya-3.13.7-1)
#   RAYA_MONOREPO   optional: an application repository whose pure-Raya packages are also tested
#   RAYA_PUSH=1     push main and the tag when green, to RAYA_PUSH_REMOTE (a remote name or URL; required with RAYA_PUSH=1)
#   RAYA_TAG=0      fast-forward main but don't tag (a patch landing between releases; the release flow tags)
#   RAYA_JOBS       ninja and tools/test.py parallelism (default: half the cores)
# Every test must pass: Raya keeps no known-failures list.
set -euo pipefail
tag="${1:?usage: $0 <release-tag>}"
root="$(cd "$(dirname "$0")/.." && pwd)"; cd "$root"
branch="$(git rev-parse --abbrev-ref HEAD)"
log_dir="$root/../raya-gate-logs/$tag"; mkdir -p "$log_dir"
jobs="${RAYA_JOBS:-$(( $(sysctl -n hw.ncpu 2>/dev/null || nproc) / 2 ))}"
fail() { echo "RAYA GATE FAILED: $*" >&2; echo "main is unchanged." >&2; exit 1; }
# gn gen the way tools/gn.ray runs it: an empty environment and tools/riptide-script as GN's script_executable
# (.gn says python3; exec_script() and action() scripts such as tools/make_version.ray are Raya now). A plain
# `gn gen` fails in a fresh tree: python3 can't run sdk_args.gni's tools/make_version.ray.
gn_gen() { env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin "$root/buildtools/gn" gen "$1" --script-executable="$root/tools/riptide-script"; }
[[ -z "$(git status --porcelain --untracked-files=no)" ]] || fail "uncommitted changes"
git merge-base --is-ancestor main HEAD || fail "$branch does not contain main"

echo "== build $branch @ $(git rev-parse --short HEAD)"
out="$root/xcodebuild/ReleaseARM64"
# The SDK hash: version.cc is regenerated per build, the snapshots' copy only
# when gn regenerates; refresh both for this HEAD or kernels fail to load.
rm -f "$out/gen/runtime/version.cc"; touch "$out/args.gn"
buildtools/ninja/ninja -j "$jobs" -C "$out" create_sdk runtime > "$log_dir/build.log" 2>&1 || fail "build (see $log_dir/build.log)"
sdk="$out/dart-sdk"

echo "== patch guards"
tool/raya_check_alias.sh "$sdk" > "$log_dir/guard-SP-001.log" 2>&1 || fail "SP-001 guard"
tool/raya_check_data_classes.sh "$sdk" > "$log_dir/guard-SP-004.log" 2>&1 || fail "SP-004 guard"
tool/raya_check_hook_sources.sh "$sdk" > "$log_dir/guard-SP-026.log" 2>&1 || fail "SP-026 guard (see $log_dir/guard-SP-026.log)"
tool/raya_check_value_web.sh "$sdk" > "$log_dir/guard-SP-002-web.log" 2>&1 || fail "SP-002 web guard"
tool/raya_check_struct_list_web.sh "$sdk" > "$log_dir/guard-SP-005-web.log" 2>&1 || fail "SP-005 web guard"
# SP-022 const functions (C1 parser and front end, C2 evaluator: the language corpus under dartk, dartkp, dart2js
# and fasta). tests/language/raya_const_functions joins tool/raya_gates.txt with C5 (dart2analyzer).
tool/raya_check_const_functions.sh "$sdk" > "$log_dir/guard-SP-022.log" 2>&1 || fail "SP-022 guard (see $log_dir/guard-SP-022.log)"
tool/raya_check_raya2js.sh "$sdk" > "$log_dir/guard-SP-033.log" 2>&1 || fail "SP-033 guard (see $log_dir/guard-SP-033.log)"
while read -r id selector opts; do
  [[ -z "$id" || "$id" == \#* ]] && continue
  # A line with its own tools/test.py options (web configurations) runs with those only.
  if [[ -n "$opts" ]]; then
    c="$(echo "$opts" | tr -c 'A-Za-z0-9_\n' '_')"
    # shellcheck disable=SC2086 # $opts is a list of options
    python3 tools/test.py -m release -a arm64 -j "$jobs" $opts --progress line "$selector" \
      > "$log_dir/test-$id-$c.log" 2>&1 || fail "$id $selector ($opts)"
    continue
  fi
  # Language selectors: dartk runs them; fasta and dart2analyzer check the
  # static-error tests' expectations (dartk skips those). AOT is the guard's.
  for cfg in "-c dartk -r vm" "-c dartkp -r dart_precompiled" "-c fasta -r none" "-c dart2analyzer -r none"; do
    [[ "$selector" == language/* && "$cfg" == *dartkp* ]] && continue
    [[ "$selector" != language/* && ( "$cfg" == *fasta* || "$cfg" == *dart2analyzer* ) ]] && continue
    c="${cfg#-c }"; c="${c%% *}"
    python3 tools/test.py -m release -a arm64 -j "$jobs" $cfg --progress line "$selector" \
      > "$log_dir/test-$id-$c.log" 2>&1 || fail "$id $selector ($cfg)"
  done
done < tool/raya_gates.txt

echo "== SP-009 Splorbird: dynamic-modules build (xcodebuild/ReleaseARM64DM) and guard"
# iOS code push needs the interpreter (dart_dynamic_modules=true), which the main build leaves out. Same args as the
# main build otherwise; built once, then incremental.
dm="$root/xcodebuild/ReleaseARM64DM"
if [[ ! -f "$dm/args.gn" ]] || ! cmp -s <(sed 's/^dart_dynamic_modules = .*/dart_dynamic_modules = true/' "$out/args.gn") "$dm/args.gn"; then
  mkdir -p "$dm"; sed 's/^dart_dynamic_modules = .*/dart_dynamic_modules = true/' "$out/args.gn" > "$dm/args.gn"
  gn_gen "$dm" > "$log_dir/build-dm-gn.log" 2>&1 || fail "gn gen $dm (see $log_dir/build-dm-gn.log)"
fi
rm -f "$dm/gen/runtime/version.cc"; touch "$dm/args.gn"
buildtools/ninja/ninja -j "$jobs" -C "$dm" dart dartvm dartaotruntime_product gen_snapshot_product vm_platform.dill \
  gen/gen_kernel_aot.dart.snapshot gen/dart2bytecode.dart.snapshot > "$log_dir/build-dm.log" 2>&1 \
  || fail "dynamic-modules build (see $log_dir/build-dm.log)"
tool/raya_check_splorbird.sh "$dm" > "$log_dir/guard-SP-009.log" 2>&1 || fail "SP-009 guard (see $log_dir/guard-SP-009.log)"
# SP-010..SP-014: linker, patch-mode loader, instance methods, unboxed adapters, verifier, engine API.
tool/raya_check_splorbird_link.sh "$dm" > "$log_dir/guard-SP-010.log" 2>&1 \
  || fail "SP-010..014 guard (see $log_dir/guard-SP-010.log)"
cat "$log_dir/guard-SP-010.log" >> "$log_dir/guard-SP-009.log"
sed 's/^/   /' "$log_dir/guard-SP-009.log" | grep 'OK:'

echo "== vm/dart (JIT and AOT), language and standalone (AOT); every test must pass"
# Raya: no known-failures list; a failing test stops the gate.
for run in "dartk vm vm/dart" "dartkp dart_precompiled vm/dart" "dartkp dart_precompiled language" \
           "dartk vm standalone" "dartkp dart_precompiled standalone"; do
  set -- $run
  log="$log_dir/${3%%/*}-$1.log"  # vm-dartk.log, vm-dartkp.log, language-dartkp.log, standalone-dartkp.log
  python3 tools/test.py -m release -a arm64 -j "$jobs" -c "$1" -r "$2" --progress line "$3" > "$log" 2>&1 || true
  # Raya (SP-017): each run leaves every test's compilation output behind (~6 GB for language AOT).
  rm -rf "$out/generated_compilations"
  grep -q "tests\{0,1\} passed" "$log" || fail "$3 $1 did not finish (see $log)"
  failed="$({ grep '^FAILED:' "$log" || true; } | awk '{print $NF}')"
  [[ -z "$failed" ]] || fail "$3 $1: $(echo $failed) (see $log)"
  echo "   $3 $1: $(grep -o '[0-9]* tests\{0,1\} passed.*\|All [0-9]* tests\{0,1\} passed' "$log" | tail -1)"
done

echo "== sanitizers: vm/dart/asan and vm/dart/tsan in ASan and TSan builds (JIT and AOT)"
# Raya (SP-017): the sanitizer tests (`Requirements=asan`/`tsan`) run here instead of being skipped. Same args as the
# main build plus is_asan/is_tsan, without codesigning_identity: an ad-hoc signature with the hardened runtime makes
# dyld refuse clang's sanitizer runtime dylib (different Team IDs). Built once, then incremental.
for san in asan tsan; do
  sd="$root/xcodebuild/Release$(echo "$san" | tr a-z A-Z)ARM64"
  want="$(sed -e "s/^is_$san = .*/is_$san = true/" -e '/^codesigning_identity/d' "$out/args.gn")"
  if [[ ! -f "$sd/args.gn" ]] || [[ "$want" != "$(cat "$sd/args.gn")" ]]; then
    mkdir -p "$sd"; echo "$want" > "$sd/args.gn"
    gn_gen "$sd" > "$log_dir/build-$san-gn.log" 2>&1 || fail "gn gen $sd (see $log_dir/build-$san-gn.log)"
  fi
  rm -f "$sd/gen/runtime/version.cc"; touch "$sd/args.gn"
  buildtools/ninja/ninja -j "$jobs" -C "$sd" dart dartvm dartaotruntime gen_snapshot vm_platform.dill run_vm_tests \
    ffi_test_functions > "$log_dir/build-$san.log" 2>&1 || fail "$san build (see $log_dir/build-$san.log)"
  for run in "dartk vm" "dartkp dart_precompiled"; do
    set -- $run
    log="$log_dir/vm-$san-$1.log"
    python3 tools/test.py -m release -a arm64 --sanitizer="$san" -j "$jobs" -c "$1" -r "$2" --progress line \
      "vm/dart/$san/.*" > "$log" 2>&1 || true
    rm -rf "$sd/generated_compilations"
    grep -q "tests\{0,1\} passed" "$log" || fail "vm/dart/$san $1 did not finish (see $log)"
    failed="$({ grep '^FAILED:' "$log" || true; } | awk '{print $NF}')"
    [[ -z "$failed" ]] || fail "vm/dart/$san $1: $(echo $failed) (see $log)"
    echo "   vm/dart/$san $1: $(grep -o '[0-9]* tests\{0,1\} passed.*\|All [0-9]* tests\{0,1\} passed' "$log" | tail -1)"
  done
done

echo "== application packages (optional)"
if [[ -n "${RAYA_MONOREPO:-}" ]]; then
  mono="$RAYA_MONOREPO"
  # An APFS clone of packages/ with the other top-level entries symlinked (for tests that read repo files); the checkout
  # itself is untouched. Raya (SP-001): the copy is a pub workspace of the monorepo's pure-Dart members
  # (tool/raya_gate_workspace.ray), so members that reach each other through the workspace resolve as in the monorepo.
  # If that workspace doesn't resolve, each package resolves on its own with `resolution: workspace` dropped, as before.
  copy="$(mktemp -d)/mono"; mkdir -p "$copy"; cp -c -R "$mono/packages" "$copy/"
  for e in "$mono"/* "$mono"/.[!.]*; do
    case "$(basename "$e")" in packages|pubspec.yaml|pubspec.lock|.dart_tool|.git) continue ;; esac
    [ -e "$e" ] && ln -s "$e" "$copy/$(basename "$e")"
  done
  pkgs="$("$sdk/bin/raya" "$root/tool/raya_gate_workspace.ray" "$mono" "$copy")"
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
else
  echo "   skipped: set RAYA_MONOREPO to an application repository to also run its pure-Raya package tests"
fi
# Flutter suites are not run here: SP-002/003 change only the standalone VM and
# SP-004 is behind an experiment flag. tool/raya_sync.sh runs them on syncs.

tagging="${RAYA_TAG:-1}"
echo "== green: fast-forward main$([[ "$tagging" == 1 ]] && echo " and tag raya-$tag")"
git checkout -q main && git merge -q --ff-only "$branch"
[[ "$tagging" == 1 ]] && git tag -a "raya-$tag" -m "Raya $tag"
if [[ "${RAYA_PUSH:-0}" == 1 ]]; then
  [[ -n "${RAYA_PUSH_REMOTE:-}" ]] || fail "RAYA_PUSH=1 needs RAYA_PUSH_REMOTE (the remote to push main and the tag to)"
  git push -q "$RAYA_PUSH_REMOTE" main $([[ "$tagging" == 1 ]] && echo "raya-$tag")
fi
echo "OK main = $(git rev-parse --short HEAD)$([[ "$tagging" == 1 ]] && echo ", tag raya-$tag")"
