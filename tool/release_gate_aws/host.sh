#!/usr/bin/env bash
# The gate's work on one EC2 host (macOS arm64 or Linux x64/arm64), started by gate.sh through SSM.
#
#   host.sh prep                       once per host, as root: AWS CLI, Node, a build user, descriptor limits
#   host.sh build <run> <sha> <plat>   clean build of <sha> from public sources, the candidate zip; uploads both
#   host.sh run <run> <plat> <host>    the segments assigned to <host> (s3://$BUCKET/runs/<run>/<plat>/assign/<host>)
#
# S3 layout under s3://$BUCKET/runs/<run>/<plat>/: build/ (out.tgz, candidate/, build.log, status), seg/<name>/
# (results.tsv, logs.tgz, status), host/<host>.log. Work tree: $RG_WORK (/Volumes/ephemeral0/rg on a Mac, the instance
# store; /opt/rg on Linux). The bootstrap is the macOS release zip (s3 inputs/) or the Linux SDK zip named in inputs/.
set -uo pipefail
BUCKET="${RG_BUCKET:?RG_BUCKET (gate.sh passes it)}"
REGION="${RG_REGION:-us-east-2}"
here="$(cd "$(dirname "$0")" && pwd)"
case "$(uname -s)" in Darwin) os=macos; W="${RG_WORK:-/Volumes/ephemeral0/rg}" ;; *) os=linux; W="${RG_WORK:-/opt/rg}" ;; esac
case "$(uname -m)" in arm64|aarch64) arch=arm64; AU=ARM64 ;; *) arch=x64; AU=X64 ;; esac
export PATH="$W/node/bin:$W/depot_tools:/usr/local/bin:/opt/homebrew/bin:/snap/bin:$PATH" AWS_DEFAULT_REGION="$REGION"
export DEPOT_TOOLS_UPDATE=0 PYTHONUNBUFFERED=1
# macOS: build with the Command Line Tools, not Xcode. Xcode 27.2's MacOSX27.2 SDK breaks Raya's linker (ld64.lld can't
# read its .tbd files); the CLT SDK links. RG_DEVELOPER_DIR overrides it.
if [[ $os == macos ]]; then
  dd="${RG_DEVELOPER_DIR:-/Library/Developer/CommandLineTools}"
  [[ -d "$dd" ]] && export DEVELOPER_DIR="$dd"
fi
s3() { aws s3 "$@" --only-show-errors; }
sdk_in() { local n; for n in raya-sdk dart-sdk; do [[ -d "$1/$n" ]] && { echo "$1/$n"; return; }; done; echo "$1/raya-sdk"; }
put_status() { printf '%s\n' "$2" | aws s3 cp - "$1" --only-show-errors; }
ncpu="$(sysctl -n hw.ncpu 2>/dev/null || nproc)"

prep() {
  mkdir -p "$W"
  if ! command -v aws >/dev/null; then
    if [[ $os == macos ]]; then
      curl -fsSL -o /tmp/AWSCLIV2.pkg https://awscli.amazonaws.com/AWSCLIV2.pkg && installer -pkg /tmp/AWSCLIV2.pkg -target / >/dev/null
    else snap install aws-cli --classic >/dev/null; fi
  fi
  if [[ ! -x "$W/node/bin/node" ]]; then
    local na; case "$os-$arch" in macos-arm64) na=darwin-arm64 ;; linux-arm64) na=linux-arm64 ;; *) na=linux-x64 ;; esac
    curl -fsSL "https://nodejs.org/dist/v22.21.1/node-v22.21.1-$na.tar.gz" | tar -xz -C "$W" && mv "$W/node-v22.21.1-$na" "$W/node"
  fi
  if [[ $os == linux ]]; then
    export DEBIAN_FRONTEND=noninteractive
    apt_install() {
      local o; o="$(apt-get -qq update 2>&1)" || { echo "$o"; return 1; }
      grep -qE '^(E:|W: Failed to fetch|Err:)|503' <<<"$o" && { echo "$o"; return 1; }
      apt-get -qq install -y git python3 curl unzip zip xz-utils clang lld libc++-dev libc++abi-dev \
        build-essential pkg-config >/dev/null
    }
    # The region's EC2 Ubuntu mirror sometimes answers 503 to everything: then the main archive (ports for arm64).
    if ! apt_install; then
      echo "apt: the EC2 mirror failed; falling back to archive.ubuntu.com / ports.ubuntu.com"
      sed -i -E 's#https?://[a-z0-9-]+\.ec2\.archive\.ubuntu\.com#http://archive.ubuntu.com#g; s#https?://[a-z0-9-]+\.ec2\.ports\.ubuntu\.com#http://ports.ubuntu.com#g' \
        /etc/apt/sources.list.d/*.sources /etc/apt/sources.list 2>/dev/null
      apt_install || { echo "apt: install failed on the fallback mirror too"; return 1; }
    fi
    id gate >/dev/null 2>&1 || useradd -m -s /bin/bash gate
    sysctl -qw fs.file-max=1048576 fs.inotify.max_user_watches=1048576 fs.inotify.max_user_instances=8192
    printf 'gate soft nofile 65536\ngate hard nofile 65536\n' > /etc/security/limits.d/gate.conf
  else
    # Descriptors: standalone/io/http_close_stack_overflow_test holds about 20256 (macOS caps by memory size).
    sysctl -w kern.maxfiles=131072 kern.maxfilesperproc=65536 >/dev/null
    pmset -a sleep 0 disksleep 0 >/dev/null 2>&1 || true
  fi
  chown -R "$(gate_user)" "$W"
  echo "PREP-OK $(uname -srm) $ncpu cores $(node --version 2>/dev/null) $(aws --version 2>&1 | cut -d' ' -f1)"
}
gate_user() { [[ $os == macos ]] && echo ec2-user || echo gate; }

build() {
  local run="$1" sha="$2" plat="$3" P="s3://$BUCKET/runs/$1/$3/build"
  local t0; t0=$(date +%s)
  put_status "$P/status" "RUNNING $(date -u +%FT%TZ) $(hostname)"
  mkdir -p "$W/dl" "$W/bootstrap"
  # bootstrap SDK
  local bz; bz="$(aws s3 cp "s3://$BUCKET/runs/$run/bootstrap-$plat" - 2>/dev/null || true)"
  [[ -n "$bz" ]] || { echo "no bootstrap named for $plat"; return 1; }
  rm -rf "$W/relsdk"; mkdir -p "$W/relsdk"
  s3 cp "s3://$BUCKET/inputs/$bz" "$W/dl/$bz" || return 1
  (cd "$W/relsdk" && unzip -q "$W/dl/$bz") || return 1
  rm -rf "$W/bootstrap/current"; cp -R "$(sdk_in "$W/relsdk")" "$W/bootstrap/current" || return 1
  export RAYA_BOOTSTRAP_STORE="$W/bootstrap"
  "$(sdk_in "$W/relsdk")/bin/raya" --version || return 1
  [[ -d "$W/depot_tools" ]] || git clone -q --depth 1 https://chromium.googlesource.com/chromium/tools/depot_tools.git "$W/depot_tools" || return 1
  # source at <sha> (a fresh checkout every run: the gate builds clean)
  rm -rf "$W/src"; mkdir -p "$W/src/sdk"; cd "$W/src/sdk" || return 1
  git init -q && git remote add origin https://github.com/riptide-compute/raya.git || return 1
  git fetch -q --depth 1 origin "$sha" && git checkout -q FETCH_HEAD || return 1
  git log --oneline -1
  python3 tool/raya_public_deps.py rewrite DEPS.public || return 1
  cd "$W/src"
  cat > .gclient <<'EOF'
solutions = [{"name": "sdk", "url": "https://github.com/riptide-compute/raya.git", "deps_file": "DEPS.public", "managed": False, "custom_deps": {}, "custom_vars": {}}]
EOF
  local ts; ts=$(date +%s)
  gclient sync --no-history --shallow -j 16 > "$W/sync.log" 2>&1 || { tail -60 "$W/sync.log"; return 1; }
  echo "sync $(( $(date +%s) - ts )) s"
  # Windows builds this same tree (its own clang, gn and ninja come from CIPD on the Windows host)
  if [[ "${RG_WIN_SRC:-0}" == 1 ]]; then
    # (GNU tar exits 1 when a file changes while it reads it: the build writes .dart_tool files; that's fine here)
    ( tar -C "$W/src" -cf "$W/win-src.tar" --exclude sdk/out --exclude sdk/xcodebuild --exclude sdk/tools/sdks \
        --exclude 'sdk/buildtools/linux-*' --exclude 'sdk/buildtools/mac-*' \
        --exclude sdk/buildtools/ninja/ninja --exclude sdk/buildtools/gn sdk; [ $? -le 1 ] \
      && aws s3 cp "$W/win-src.tar" "s3://$BUCKET/runs/$run/windows-x64/src.tar" --only-show-errors \
      && rm -f "$W/win-src.tar" && echo "windows source tree uploaded" ) &
  fi
  cd "$W/src/sdk"
  local out; [[ $os == macos ]] && out=xcodebuild/Release$AU || out=out/Release$AU
  ts=$(date +%s)
  # create_sdk runtime (tool/raya_build.sh), DDC's test packages (-c ddc) and libraya_runtime (raya compile shared)
  local targets="${RG_BUILD_TARGETS:-ddc_stable_test raya_runtime}" bcmd=(tool/raya_build.sh)
  if [[ $plat == macos-x64 && $arch == arm64 ]]; then
    # the Intel Mac SDK on an Apple silicon host: tools/build.ray --arch x64 (its host tools run under Rosetta 2)
    out=xcodebuild/ReleaseX64; bcmd=("$(sdk_in tools/sdks)/bin/raya" tools/build.ray --mode release --arch x64 create_sdk runtime)
  fi
  # shellcheck disable=SC2086
  if ! "${bcmd[@]}" $targets > "$W/build.log" 2>&1; then
    tail -120 "$W/build.log"; s3 cp "$W/build.log" "$P/build.log"; return 1
  fi
  echo "build $(( $(date +%s) - ts )) s"; tail -3 "$W/build.log"
  s3 cp "$W/build.log" "$P/build.log"
  # the candidate zip: raya-<version>-<plat>.zip with libraya_runtime next to the SDK's internal libraries
  local ver; ver=$("$(sdk_in "$out")/bin/raya" --version 2>&1 | sed -n 's/^Raya \([^ ]*\) .*/\1/p' | head -1)
  [[ -n "$ver" ]] || { echo "no version in raya --version"; return 1; }
  local zip="raya-$ver-$plat.zip" stage="$W/stage" dist="$W/candidate"
  rm -rf "$stage" "$dist"; mkdir -p "$stage" "$dist"; local sn=raya-sdk
  local lib; lib=$(ls "$out"/libraya_runtime.{dylib,so} 2>/dev/null | head -1)
  # the release layout: raya-sdk/ with bin/raya, rayavm, rayaaotruntime (tool/raya_package_sdk.py)
  python3 tool/raya_package_sdk.py "$(sdk_in "$out")" "$stage" ${lib:+--runtime-lib "$lib"} || return 1
  "$stage/raya-sdk/bin/raya" --version || return 1
  (cd "$stage" && zip -qry "$dist/$zip" raya-sdk) || return 1
  (cd "$dist" && { shasum -a 256 "$zip" 2>/dev/null || sha256sum "$zip"; } > SHA256SUMS)
  {
    echo "zip: $zip"; echo "version: $("$stage/$sn/bin/raya" --version 2>&1 | head -1)"
    echo "source: riptide-compute/raya $sha"
    echo "build: clean EC2 build (fresh checkout, gclient sync from public sources, tool/raya_build.sh ddc_stable_test raya_runtime)"
    echo "bootstrap: $bz"; echo "host: $(uname -srm), $ncpu cores$( [[ $os == macos ]] && echo ", macOS $(sw_vers -productVersion), $(sysctl -n machdep.cpu.brand_string)")"
    echo "sha256: $(cut -d' ' -f1 "$dist/SHA256SUMS")"; echo "entries: $(unzip -Z1 "$dist/$zip" | wc -l | tr -d ' ')"
  } | tee "$dist/MANIFEST.txt"
  unzip -Z1 "$W/dl/$bz" | sort > "$W/rel.txt"; unzip -Z1 "$dist/$zip" | sort > "$W/cand.txt"
  diff "$W/rel.txt" "$W/cand.txt" > "$dist/layout-vs-bootstrap.diff" || true
  s3 cp --recursive "$dist" "$P/candidate/" || return 1
  # the build tree for other hosts of this platform (the GitHub workflow's "build" artifact)
  echo "$sha" > .rg-sha
  tar -C "$(dirname "$out")" -czf "$W/out.tgz" --exclude "$(basename "$out")/obj" --exclude '*.dSYM' "$(basename "$out")"
  s3 cp "$W/out.tgz" "$P/out.tgz" || return 1
  put_status "$P/status" "OK $(( $(date +%s) - t0 )) s $(date -u +%FT%TZ) $ver"
  echo "BUILD-OK $plat $sha $(( $(date +%s) - t0 )) s"
}

candidate_sdk() {  # unzip the candidate once per host
  local run="$1" plat="$2" P="s3://$BUCKET/runs/$1/$2/build"
  if [[ ! -x "$(sdk_in "$W/candsdk")/bin/raya" ]]; then
    rm -rf "$W/candsdk" "$W/candzip"; mkdir -p "$W/candsdk" "$W/candzip"
    s3 cp --recursive "$P/candidate/" "$W/candzip/"
    (cd "$W/candsdk" && unzip -q "$W"/candzip/raya-*.zip)
  fi
  sdk_in "$W/candsdk"
}

run_segments() {
  local run="$1" plat="$2" host="$3" R="s3://$BUCKET/runs/$1/$2"
  local list="$W/assign-$host.txt"
  aws s3 cp "$R/assign/$host" "$list" --only-show-errors || { echo "no assignment for $host"; return 1; }
  cd "$W/src/sdk"
  local cand; cand="$(candidate_sdk "$run" "$plat")"
  RAYA_EXPECT_VERSION="$(aws s3 cp "s3://$BUCKET/runs/$run/expect-version" - 2>/dev/null | head -1)"; export RAYA_EXPECT_VERSION
  while IFS= read -r seg; do
    [[ -z "$seg" ]] && continue
    local n; n="$(echo "$seg" | tr ' /' '__')"
    local L="$W/logs/$n"; rm -rf "$L"; mkdir -p "$L"
    put_status "$R/seg/$n/status" "RUNNING $(date -u +%FT%TZ) $host"
    local t0; t0=$(date +%s)
    # shellcheck disable=SC2086
    RAYA_CI_LOGS="$L" RAYA_CANDIDATE_SDK="$cand" bash "$here/segment.sh" $seg > "$L/segment.out" 2>&1
    local rc=$? dt=$(( $(date +%s) - t0 ))
    [[ -s "$L/results.tsv" ]] || printf 'FAIL\t%s\tno result (rc %s): %s\n' "$seg" "$rc" "$(tail -c 600 "$L/segment.out" | tr '\n\t' '  ')" > "$L/results.tsv"
    tar -C "$W/logs" -czf "$W/logs/$n.tgz" "$n"
    s3 cp "$L/results.tsv" "$R/seg/$n/results.tsv"; s3 cp "$W/logs/$n.tgz" "$R/seg/$n/logs.tgz"
    put_status "$R/seg/$n/status" "DONE rc=$rc ${dt}s $(date -u +%FT%TZ) $host"
    echo "$(date -u +%T) $seg: rc=$rc ${dt}s"
    rm -rf "$W/logs/$n.tgz"
  done < "$list"
  echo "RUN-DONE $host"
}

cmd="${1:?usage: host.sh prep|build|run ...}"; shift
case "$cmd" in
  prep) prep ;;
  build) build "$@" ;;
  run) run_segments "$@" ;;
  all)  # all <run> <sha> <plat> <host>: build, then this host's segments; the log goes to S3 as it runs
    run="$1"; sha="$2"; plat="$3"; host="$4"; mkdir -p "$W"
    hl="$W/host-$host.log"; : > "$hl"
    ( while sleep 60; do aws s3 cp "$hl" "s3://$BUCKET/runs/$run/$plat/host/$host.log" --only-show-errors; done ) &
    up=$!
    if build "$run" "$sha" "$plat" >> "$hl" 2>&1; then run_segments "$run" "$plat" "$host" >> "$hl" 2>&1
    else put_status "s3://$BUCKET/runs/$run/$plat/build/status" "FAIL $(date -u +%FT%TZ)"; echo "BUILD-FAILED" >> "$hl"; fi
    kill $up; aws s3 cp "$hl" "s3://$BUCKET/runs/$run/$plat/host/$host.log" --only-show-errors ;;
  *) echo "unknown command $cmd" >&2; exit 2 ;;
esac
