#!/usr/bin/env bash
# One release-gate segment on this machine (macOS arm64, Linux x64/arm64, or Windows x64 under Git Bash), from the
# root of a checkout whose SDK is already built (host.sh build). The same checks as the GitHub workflow's segments
# (tool/raya_gate_ci.sh on ci/release-gate): every check in the segment runs, one line per check goes to
# $RAYA_CI_RESULTS (<status>\t<check>\t<detail>), and the exit status is 1 if any check failed.
#
# A check a platform can't run by design is recorded as SKIP with the reason (rec SKIP <check> <reason>).
# Usage: segment.sh guards | guards-release | docs-build | docs-release | bench | smoke
#        segment.sh gates [K/N]                                   tool/raya_gates.txt, every N-th line from K
#        segment.sh dm                                            dynamic-modules build and the Splorbird guards
#        segment.sh suite <compiler> <runtime> <selector> [K/N]   one tools/test.py run (sharded)
#        segment.sh san <asan|tsan>                               sanitizer build and its JIT + AOT tests
# Environment: RAYA_CANDIDATE_SDK (guards-release, docs-release, bench: the unzipped candidate's SDK folder),
#   RAYA_CI_LOGS, RAYA_CI_RESULTS, RAYA_JOBS, RAYA_TEST_TIMEOUT (seconds per test, default 180).
set -uo pipefail
root="$(pwd)"
[[ -f "$root/tools/test.py" ]] || { echo "segment.sh: run from the checkout root" >&2; exit 2; }
case "$(uname -m)" in arm64|aarch64) arch=arm64; AU=ARM64 ;; *) arch=x64; AU=X64 ;; esac
case "$(uname -s)" in
  Darwin) os=macos; outbase="$root/xcodebuild" ;;
  Linux) os=linux; outbase="$root/out" ;;
  MINGW*|MSYS*|CYGWIN*) os=windows; outbase="$root/out" ;;
  *) echo "segment.sh: unsupported OS $(uname -s)" >&2; exit 2 ;;
esac
exe=""; [[ $os == windows ]] && exe=.exe
py=python3; [[ $os == windows ]] && py=python
out="$outbase/Release$AU"
# The SDK folder's name (raya-sdk, or dart-sdk in older builds), in a build output or an unzipped release.
sdk_in() { local n; for n in raya-sdk dart-sdk; do [[ -d "$1/$n" ]] && { echo "$1/$n"; return; }; done; echo "$1/raya-sdk"; }
sdk="$(sdk_in "$out")"
log_dir="${RAYA_CI_LOGS:-$root/../raya-gate-logs}"; mkdir -p "$log_dir"
results="${RAYA_CI_RESULTS:-$log_dir/results.tsv}"
ncpu="$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo "${NUMBER_OF_PROCESSORS:-8}")"
jobs="${RAYA_JOBS:-$ncpu}"
timeout="${RAYA_TEST_TIMEOUT:-180}"
failed=0
rec() { printf '%s\t%s\t%s\n' "$1" "$2" "$3" | tee -a "$results"; [[ "$1" == FAIL ]] && failed=1; return 0; }
tail_of() { tail -c 1500 "$1" | tr '\n\t\r' '   '; }

# One tools/test.py run; records passed / failed counts and the failing tests. Compilation output stays (host.sh
# removes the tree at the end): another segment may be running test.py on the same build.
testpy_in() {  # testpy_in <check name> <log> <test.py args...>
  local name="$1" log="$2"; shift 2
  # Windows AOT runs the format Raya ships there (raya compile exe / aot-snapshot): ELF, which dartaotruntime loads
  # with its own loader and registers unwind records for. test.py's default, an assembled DLL, has no unwind records,
  # so a crash in AOT code can't reach the crash handler.
  local fmt=()
  [[ $os == windows && " $* " == *" dartkp "* ]] && fmt=(--gen-snapshot-format=elf)
  "$py" tools/test.py -m release -a "$arch" -j "$jobs" -t "$timeout" --progress line ${fmt[@]+"${fmt[@]}"} "$@" > "$log" 2>&1
  local rc=$?
  local summary; summary="$(grep -o '[0-9]* tests\{0,1\} passed.*\|All [0-9]* tests\{0,1\} passed' "$log" | tail -1)"
  local fails; fails="$({ grep '^FAILED:' "$log" || true; } | awk '{print $NF}' | tr -d '\r' | tr '\n' ' ')"
  if [[ -z "$summary" ]]; then rec FAIL "$name" "did not finish (rc $rc): $(tail_of "$log")"
  elif [[ -n "$fails" ]]; then rec FAIL "$name" "$summary; FAILED: $fails"
  elif [[ $rc -ne 0 ]]; then rec FAIL "$name" "$summary; rc $rc: $(tail_of "$log")"
  else rec PASS "$name" "$summary"; fi
}

# gn gen the way tools/gn.ray runs it: an empty environment and tools/riptide-script as GN's script_executable.
gn_gen() { env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME="$HOME" ${DEVELOPER_DIR:+DEVELOPER_DIR="$DEVELOPER_DIR"} "$root/buildtools/gn" gen "$1" --script-executable="$root/tools/riptide-script"; }
shard_args() { [[ -n "${1:-}" ]] && echo "--shards ${1#*/} --shard ${1%/*}"; }

guards() {  # guards <sdk>
  local gsdk="$1"
  for g in "SP-001 raya_check_alias" "SP-004 raya_check_data_classes" "SP-026 raya_check_hook_sources" \
           "SP-002-web raya_check_value_web" "SP-005-web raya_check_struct_list_web" "SP-022 raya_check_const_functions" \
           "SP-033 raya_check_raya2js"; do
    set -- $g
    # SP-022 runs the front end's test suites from source; they load the platform from the SDK's parent folder. A
    # release zip has it only in <sdk>/lib/_internal, so for that guard the zip's own dills are staged next to it.
    local staged=()
    if [[ "$1" == SP-022 ]]; then
      for d in vm_platform.dill vm_platform_strong.dill; do
        if [[ ! -e "$gsdk/../$d" ]]; then cp "$gsdk/lib/_internal/$d" "$gsdk/../$d"; staged+=("$gsdk/../$d"); fi
      done
    fi
    if bash tool/$2.sh "$gsdk" > "$log_dir/guard-$1.log" 2>&1; then rec PASS "guard $1 ($2)" "$(tail -1 "$log_dir/guard-$1.log")"
    else rec FAIL "guard $1 ($2)" "$(tail_of "$log_dir/guard-$1.log")"; fi
    [[ ${#staged[@]} -gt 0 ]] && rm -f "${staged[@]}"
  done
}

# The Splorbird guards emit a Mach-O dylib and sign it: Splorbird is iOS code push, so they run on macOS only and
# every other platform records them as skipped by platform.
splorbird_guard() {  # splorbird_guard <script> <label> <dm out>
  local g="$1" label="$2" dm="$3"
  if [[ $os != macos ]]; then
    rec SKIP "guard $label ($g)" "iOS-only (Mach-O dylib code push); runs on macOS"
    return 0
  fi
  if bash "tool/$g.sh" "$dm" > "$log_dir/guard-$label.log" 2>&1; then
    rec PASS "guard $label ($g)" "$(grep -c 'OK:' "$log_dir/guard-$label.log") OK lines"
  else rec FAIL "guard $label ($g)" "$(tail_of "$log_dir/guard-$label.log")"; fi
  return 0
}

seg="${1:?segment}"
case "$seg" in
guards) guards "$sdk" ;;
guards-release)
  [[ -n "${RAYA_CANDIDATE_SDK:-}" ]] || { rec FAIL "guards-release" "RAYA_CANDIDATE_SDK not set"; exit 1; }
  guards "$RAYA_CANDIDATE_SDK" ;;
docs-build|docs-release)
  s="$sdk"; what="fresh build"
  [[ $seg == docs-release ]] && { s="${RAYA_CANDIDATE_SDK:?}"; what="candidate zip"; }
  if bash tool/raya_docs_check.sh "$s/bin/raya$exe" > "$log_dir/docs.log" 2>&1; then st=PASS; else st=FAIL; fi
  rec $st "docs samples ($what)" "$(tail -3 "$log_dir/docs.log" | tr '\n\t\r' '   ')" ;;
bench)
  s="${RAYA_CANDIDATE_SDK:?}"
  b="$root/benchmarks/raya_vs_c"
  # Windows: the checkout's clang (buildtools/win-x64, from DEPS) links against the VS Build Tools' libraries.
  if [[ $os == windows && -z "${CC:-}" ]]; then
    wc="$root/buildtools/win-x64/clang/bin"
    export CC="$wc/clang.exe" CXX="$wc/clang++.exe"
  fi
  {
    echo "host: $(uname -srm), $ncpu cores; $("${CXX:-clang++}" --version 2>/dev/null | head -1 || c++ --version | head -1)"
    "$s/bin/raya$exe" --version; echo "load before: $(uptime)"
  } > "$log_dir/bench-machine.txt" 2>&1
  ok=1
  for step in build run analyze verify; do
    if [[ $step == build ]]; then (cd "$b" && RAYA="$s/bin/raya$exe" "$s/bin/raya$exe" run build.ray) > "$log_dir/bench-$step.txt" 2>&1 || ok=0
    else (cd "$b" && PATH="$s/bin:$PATH" "$s/bin/raya$exe" run $step.ray) > "$log_dir/bench-$step.txt" 2>&1 || ok=0; fi
    [[ $ok == 1 ]] || { rec FAIL "Raya vs C benchmarks ($step)" "$(tail_of "$log_dir/bench-$step.txt")"; break; }
  done
  [[ -d "$b/results" ]] && cp -R "$b/results" "$log_dir/bench-results"
  [[ $ok == 1 ]] && rec PASS "Raya vs C benchmarks (build, run, analyze, verify)" "$(tail -4 "$log_dir/bench-verify.txt" | tr '\n\t\r' '   ')" ;;
smoke)
  # What a new user does with the zip: a clean HOME and pub cache, only the SDK's bin on PATH.
  s="${RAYA_CANDIDATE_SDK:?}"; want="${RAYA_EXPECT_VERSION:-}"
  # Packaging: nothing from a developer's checkout or agent tooling, and no secrets, in the zip.
  bad="$(cd "$s/.." && find . \( -name .git -o -name .github -o -name .claude -o -name .gemini -o -name .direnv \
          -o -name .agents -o -name agent-artifacts -o -name AGENTS.md -o -name CLAUDE.md -o -name GEMINI.md \
          -o -name '.env' -o -name '.env.*' -o -name '*.pem' -o -name '*.key' -o -name '*.p12' -o -name '*.pfx' \
          -o -name 'id_rsa*' -o -name 'id_ed25519*' -o -name '.netrc' -o -name '.npmrc' -o -name '.pypirc' \) -print \
          2>/dev/null | head -20)"
  if [[ -z "$bad" ]]; then rec PASS "smoke packaging" "no checkout, agent or secret files in the zip"
  else rec FAIL "smoke packaging" "found: $(echo "$bad" | tr '\n' ' ')"; fi
  t="$(mktemp -d)"; mkdir -p "$t/home" "$t/w"
  r() { env -i PATH="$s/bin:/usr/bin:/bin:/usr/sbin:/sbin${SYSTEMROOT:+:$PATH}" HOME="$t/home" USERPROFILE="$t/home" \
          LOCALAPPDATA="$t/home" APPDATA="$t/home" PUB_CACHE="$t/pub" SYSTEMROOT="${SYSTEMROOT:-}" TEMP="$t" TMP="$t" \
          "$s/bin/raya$exe" "$@"; }
  export -f r; export s t exe
  chk() { local name="$1"; shift; if out="$("$@" 2>&1)"; then rec PASS "smoke $name" "$(echo "$out" | tail -1 | tr '\t\r' '  ' | cut -c1-200)"
          else rec FAIL "smoke $name" "$(echo "$out" | tail -5 | tr '\n\t\r' '   ' | cut -c1-600)"; fi; }
  v="$(r --version 2>&1 | head -1)"
  if [[ -n "$want" && "$v" != "Raya $want "* ]]; then rec FAIL "smoke version" "want Raya $want, got: $v"; else rec PASS "smoke version" "$v"; fi
  printf "void main() {\n  print('Hello, Raya!');\n}\n" > "$t/w/hello.ray"
  chk "run file" bash -c 'cd "$1" && shift && "$@" run hello.ray | grep -qx "Hello, Raya!" && echo "Hello, Raya!"' _ "$t/w" r
  chk create bash -c 'cd "$1" && shift && "$@" create my_app >/dev/null && test -f my_app/bin/my_app.ray && echo created' _ "$t/w" r
  chk "run project" bash -c 'cd "$1/my_app" && shift && "$@" run | grep "Hello world: 42!"' _ "$t/w" r
  # raya test on the new project: package:test from pub.dev, run through the SDK's frontend server (0.4.0 #46: pub
  # must map the SDK's release file names in downloaded packages)
  chk "test project" bash -c 'cd "$1/my_app" && shift && test -d test && "$@" test 2>&1 | tail -3 | grep "All tests passed"' _ "$t/w" r
  chk "compile exe" bash -c 'cd "$1/my_app" && shift && "$@" compile exe bin/my_app.ray -o "app'"$exe"'" >/dev/null && "./app'"$exe"'" | grep "Hello world: 42!"' _ "$t/w" r
  chk "compile aot-snapshot" bash -c 'cd "$1" && shift && "$@" compile aot-snapshot hello.ray -o hello.aot >/dev/null && echo ok' _ "$t/w" r
  # the snapshot runs on the SDK's AOT runtime (macOS 27 killed it when the runtime mapped an ELF snapshot's code)
  x() { local b="$1"; shift; env -i PATH="$s/bin:/usr/bin:/bin:/usr/sbin:/sbin${SYSTEMROOT:+:$PATH}" HOME="$t/home" USERPROFILE="$t/home" \
          SYSTEMROOT="${SYSTEMROOT:-}" TEMP="$t" TMP="$t" "$s/bin/$b$exe" "$@"; }
  # the SDK's AOT runtime, gen_snapshot, AOT front end and platform, whatever this SDK names them
  aotrt=""; for b in rayaaotruntime raya_aot_runtime raya-aot-runtime dartaotruntime; do
    [[ -x "$s/bin/$b$exe" ]] && { aotrt="$b"; break; }; done
  gsnap="$(cd "$s/bin" && ls utils/*gen_snapshot*$exe 2>/dev/null | head -1)"; gsnap="${gsnap%$exe}"
  gkaot="$(ls "$s"/bin/snapshots/gen_kernel_aot*.snapshot 2>/dev/null | head -1)"
  vmplat="$(ls "$s"/lib/_internal/vm_platform_strong.dill "$s"/lib/_internal/vm_platform.dill 2>/dev/null | head -1)"
  export -f x; export aotrt gsnap gkaot vmplat
  chk "run aot-snapshot" bash -c 'cd "$1" && x "$aotrt" hello.aot | grep -x "Hello, Raya!"' _ "$t/w"
  # an ELF snapshot (gen_snapshot's portable format, what --target-os=linux|android emit) on every host's runtime
  chk "run ELF aot-snapshot" bash -c 'cd "$1" && x "$aotrt" "$gkaot" --aot \
      --platform="$vmplat" -o hello_aot.dill hello.ray >/dev/null \
    && x "$gsnap" --snapshot-kind=app-aot-elf --elf=hello.elf hello_aot.dill >/dev/null \
    && x "$aotrt" hello.elf | grep -x "Hello, Raya!"' _ "$t/w"
  # Raya's C API: a native extension built with only the zip's include/ (raya_*.h, raya_api_dl.c), loaded through
  # raya:ffi under the JIT VM and as an AOT executable; include/ has nothing else; the runtimes export Raya_*.
  if [[ -f runtime/tests/raya_c_api/extension/run.sh ]]; then
    ccx="${CC:-}"
    [[ $os == windows && -z "$ccx" ]] && ccx="$root/buildtools/win-x64/clang/bin/clang.exe"
    [[ $os == macos && -z "$ccx" ]] && ccx=/usr/bin/clang
    CC="${ccx:-}" bash runtime/tests/raya_c_api/extension/run.sh "$s" > "$log_dir/c-api-extension.log" 2>&1
    if [[ $? -eq 0 ]]; then rec PASS "smoke c api extension" "$(grep -c '^ok ' "$log_dir/c-api-extension.log") checks: $(tail -1 "$log_dir/c-api-extension.log")"
    else rec FAIL "smoke c api extension" "$(grep '^FAIL' "$log_dir/c-api-extension.log" | head -5 | tr '\n\t\r' '   ' | cut -c1-600)"; fi
  fi
  rm -rf "$t" ;;
gates)
  k=1; n=1; [[ -n "${2:-}" ]] && { k=${2%/*}; n=${2#*/}; }
  i=0
  while read -r id selector opts; do
    [[ -z "$id" || "$id" == \#* ]] && continue
    i=$((i + 1)); (( (i - k) % n == 0 )) || continue
    if [[ -n "$opts" ]]; then
      c="$(echo "$opts" | tr -c 'A-Za-z0-9_\n' '_')"
      # shellcheck disable=SC2086
      testpy_in "$id $selector ($opts)" "$log_dir/test-$id-$c-$i.log" $opts "$selector"
      continue
    fi
    for cfg in "-c dartk -r vm" "-c dartkp -r dart_precompiled" "-c fasta -r none" "-c dart2analyzer -r none"; do
      [[ "$selector" == language/* && "$cfg" == *dartkp* ]] && continue
      [[ "$selector" != language/* && ( "$cfg" == *fasta* || "$cfg" == *dart2analyzer* ) ]] && continue
      c="${cfg#-c }"; c="${c%% *}"
      # shellcheck disable=SC2086
      testpy_in "$id $selector ($cfg)" "$log_dir/test-$id-$c-$i.log" $cfg "$selector"
    done
  done < tool/raya_gates.txt ;;
dm)
  dm="$outbase/Release${AU}DM"
  mkdir -p "$dm"; sed 's/^dart_dynamic_modules = .*/dart_dynamic_modules = true/' "$out/args.gn" > "$dm/args.gn"
  if ! gn_gen "$dm" > "$log_dir/build-dm-gn.log" 2>&1; then rec FAIL "SP-009 gn gen" "$(tail_of "$log_dir/build-dm-gn.log")"
  elif ! buildtools/ninja/ninja -j "$jobs" -C "$dm" dart dartvm dartaotruntime_product gen_snapshot_product vm_platform.dill \
      gen/gen_kernel_aot.dart.snapshot gen/dart2bytecode.dart.snapshot > "$log_dir/build-dm.log" 2>&1; then
    rec FAIL "SP-009 dynamic-modules build" "$(tail_of "$log_dir/build-dm.log")"
  else
    rec PASS "SP-009 dynamic-modules build" ""
    splorbird_guard raya_check_splorbird SP-009 "$dm"
    splorbird_guard raya_check_splorbird_link SP-010..014 "$dm"
  fi ;;
suite)
  c="$2"; r="$3"; sel="$4"; sh="${5:-}"
  [[ "$sel" == vm-suite ]] && sel=vm/dart
  name="$sel $c${sh:+ shard $sh}"
  # shellcheck disable=SC2046
  testpy_in "$name" "$log_dir/${sel%%/*}-$c-${sh/\//of}.log" -c "$c" -r "$r" $(shard_args "$sh") "$sel" ;;
san)
  san="$2"
  sd="$outbase/Release$(echo "$san" | tr a-z A-Z)$AU"
  mkdir -p "$sd"; sed -e "s/^is_$san = .*/is_$san = true/" -e '/^codesigning_identity/d' "$out/args.gn" > "$sd/args.gn"
  if ! gn_gen "$sd" > "$log_dir/build-$san-gn.log" 2>&1; then rec FAIL "$san gn gen" "$(tail_of "$log_dir/build-$san-gn.log")"
  elif ! buildtools/ninja/ninja -j "$jobs" -C "$sd" dart dartvm dartaotruntime gen_snapshot vm_platform.dill run_vm_tests \
      ffi_test_functions > "$log_dir/build-$san.log" 2>&1; then rec FAIL "$san build" "$(tail_of "$log_dir/build-$san.log")"
  else
    rec PASS "$san build" ""
    for run in "dartk vm" "dartkp dart_precompiled"; do
      set -- $run
      testpy_in "vm/dart/$san $1" "$log_dir/vm-$san-$1.log" --sanitizer="$san" -c "$1" -r "$2" "vm/dart/$san/.*"
    done
  fi ;;
*) echo "unknown segment $seg" >&2; exit 2 ;;
esac
exit $failed
