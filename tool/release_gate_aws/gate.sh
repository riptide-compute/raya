#!/usr/bin/env bash
# Raya's full release gate on AWS (us-east-2): the GitHub workflow's segments (ci/release-gate) on EC2 Mac, Linux
# (x64 + arm64) and Windows hosts, in parallel. Results go to s3://$RG_BUCKET/runs/<run>/ and a summary HTML page.
# Run from any machine with AWS credentials (it only launches, dispatches and watches).
#
#   tool/release_gate_aws/gate.sh [REF]                  start a run on REF (branch, tag or commit; default main) and
#                                                        watch it to the end; Linux and Windows hosts are terminated
#   tool/release_gate_aws/gate.sh watch <run>            reattach to a run
#   tool/release_gate_aws/gate.sh summary <run>          rebuild the summary page
#   tool/release_gate_aws/gate.sh add-windows <run> <k>...   launch Windows shard(s) k that no region could launch
#   tool/release_gate_aws/gate.sh down <run>             terminate the run's Linux and Windows instances
#
# Environment:
#   RG_PLATFORMS   default "macos-arm64 linux-x64 linux-arm64 windows-x64"
#   RG_SEGMENTS    "all" (default) or a comma-separated subset of segments.txt (re-run what failed)
#   RG_WINDOWS_HOSTS  Windows hosts for windows-x64 (default 1); each builds and runs every N-th segment
#   RG_MAC_HOSTS   EC2 Mac instances (Name tags) for macos-arm64, default "raya-gate-mac-1"; they are kept running
#   RG_PROFILE     AWS profile (default s7); RG_BUCKET, RG_REGION
#   RG_LINUX_X64_TYPE / RG_LINUX_ARM64_TYPE / RG_WINDOWS_TYPE   instance types (c7i.16xlarge / c7g.16xlarge / c7i.16xlarge)
# Bootstraps (s3://$RG_BUCKET/inputs/): RG_BOOT_MAC, RG_BOOT_LINUX_X64, RG_BOOT_LINUX_ARM64, RG_BOOT_WINDOWS.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
export AWS_PROFILE="${RG_PROFILE:-s7}" AWS_REGION="${RG_REGION:-us-east-2}" AWS_DEFAULT_REGION="${RG_REGION:-us-east-2}"
BUCKET="${RG_BUCKET:-raya-gate-aws-$(aws sts get-caller-identity --query Account --output text)}"
PLATFORMS="${RG_PLATFORMS:-macos-arm64 linux-x64 linux-arm64 windows-x64}"   # also: macos-x64 (built on the Mac host)
MAC_HOSTS="${RG_MAC_HOSTS:-raya-gate-mac-1}"
BOOT_MAC="${RG_BOOT_MAC:-raya-0.3.4-macos-arm64.zip}"
BOOT_LINUX_X64="${RG_BOOT_LINUX_X64:-raya-sweep-44710185ef-linux-x64.zip}"
BOOT_LINUX_ARM64="${RG_BOOT_LINUX_ARM64:-raya-sweep-44710185ef-linux-arm64.zip}"
BOOT_WINDOWS="${RG_BOOT_WINDOWS:-raya-sweep-44710185ef-windows-x64.zip}"
LEDGER="${RG_LEDGER:-$HOME/.raya-gate-aws-ledger.txt}"
PROFILE_NAME=raya-gate-role
SG_NAME=raya-gate-sg
ledger() { mkdir -p "$(dirname "$LEDGER")"; echo "$(date -u +%FT%TZ) $*" | tee -a "$LEDGER"; }
s3put() { printf '%s\n' "$2" | aws s3 cp - "s3://$BUCKET/$1" --only-show-errors; }
s3get() { aws s3 cp "s3://$BUCKET/$1" - 2>/dev/null; }

ssm_send() {  # ssm_send <instance> <AWS-RunShellScript|AWS-RunPowerShellScript> <run> <script text> [region]
  local params
  params=$(python3 -c 'import json,sys; print(json.dumps({"commands":[sys.argv[1]],"executionTimeout":["172800"]}))' "$4")
  aws ssm send-command --region "${5:-$AWS_REGION}" --instance-ids "$1" --document-name "$2" --parameters "$params" --comment "raya-gate $3" \
    --output-s3-bucket-name "$BUCKET" --output-s3-key-prefix "runs/$3/ssm" --query Command.CommandId --output text
}
wait_ssm_online() {  # wait_ssm_online <region> <instance>...
  local i reg="$1"; shift
  for i in "$@"; do
    until [[ "$(aws ssm describe-instance-information --region "$reg" --filters "Key=InstanceIds,Values=$i" --query 'InstanceInformationList[0].PingStatus' --output text 2>/dev/null)" == Online ]]; do sleep 15; done
    echo "$i online in SSM"
  done
}

segments_for() {  # segments_for <platform>: the segments (one per line) this platform runs
  local flag; case "$1" in macos-*) flag=m ;; linux-*) flag=l ;; windows-*) flag=w ;; esac
  local want="${RG_SEGMENTS:-all}"
  grep -v '^#' "$here/segments.txt" | awk -F'\t' -v f="$flag" 'NF >= 2 && index($2, f) {print $1}' | while IFS= read -r s; do
    if [[ "$want" == all ]] || [[ ",$want," == *",$s,"* ]]; then echo "$s"; fi
  done
}

# Linux and Windows hosts go to the first region in RG_EC2_REGIONS with vCPU room. A region with a VPC tagged
# Name=riptide-linux-build (us-east-1: its default VPC doesn't register with SSM) uses that VPC; otherwise the default VPC.
EC2_REGIONS="${RG_EC2_REGIONS:-us-east-2 us-east-1}"
net() {  # net <region>: prints "<subnet> <security group>"
  local reg="$1" vpc sg subnet
  vpc=$(aws ec2 describe-vpcs --region "$reg" --filters Name=tag:Name,Values=riptide-linux-build --query 'Vpcs[0].VpcId' --output text)
  if [[ "$vpc" != None && -n "$vpc" ]]; then
    subnet=$(aws ec2 describe-subnets --region "$reg" --filters Name=vpc-id,Values="$vpc" --query 'Subnets[0].SubnetId' --output text)
    sg=$(aws ec2 describe-security-groups --region "$reg" --filters Name=vpc-id,Values="$vpc" Name=group-name,Values=riptide-linux-build --query 'SecurityGroups[0].GroupId' --output text)
  else
    vpc=$(aws ec2 describe-vpcs --region "$reg" --filters Name=is-default,Values=true --query 'Vpcs[0].VpcId' --output text)
    subnet=$(aws ec2 describe-subnets --region "$reg" --filters Name=default-for-az,Values=true Name=availability-zone,Values="${reg}a" --query 'Subnets[0].SubnetId' --output text)
    sg=$(aws ec2 describe-security-groups --region "$reg" --filters Name=group-name,Values=$SG_NAME Name=vpc-id,Values="$vpc" --query 'SecurityGroups[0].GroupId' --output text)
    if [[ "$sg" == None || -z "$sg" ]]; then
      sg=$(aws ec2 create-security-group --region "$reg" --group-name $SG_NAME --description "raya release gate (egress only, SSM)" --vpc-id "$vpc" --query GroupId --output text)
    fi
  fi
  echo "$subnet $sg"
}

launch() {  # launch <platform> <run> [name]: prints "<instance id> <region> <type>"
  local plat="$1" run="$2" name="${3:-raya-gate-$1}" type param vol=1000 ud reg
  case "$plat" in
    linux-x64) type="${RG_LINUX_X64_TYPE:-c7i.16xlarge}"; param=/aws/service/canonical/ubuntu/server/24.04/stable/current/amd64/hvm/ebs-gp3/ami-id ;;
    linux-arm64) type="${RG_LINUX_ARM64_TYPE:-c7g.16xlarge}"; param=/aws/service/canonical/ubuntu/server/24.04/stable/current/arm64/hvm/ebs-gp3/ami-id ;;
    windows-x64) type="${RG_WINDOWS_TYPE:-c7i.16xlarge}"; vol=500; param=/aws/service/ami-windows-latest/Windows_Server-2025-English-Full-Base ;;
  esac
  # dead-man switch: 14 h, then the instance shuts down (and terminates)
  if [[ $plat == windows-* ]]; then ud=$'<powershell>\nshutdown /s /t 50400\n</powershell>'
  else ud=$'#!/bin/bash\nshutdown -h +840\n'; fi
  for reg in $EC2_REGIONS; do
    local ami n id err
    ami=$(aws ssm get-parameter --region "$reg" --name "$param" --query Parameter.Value --output text)
    read -r subnet sg <<<"$(net "$reg")"
    id=$(aws ec2 run-instances --region "$reg" --image-id "$ami" --instance-type "$type" --subnet-id "$subnet" --security-group-ids "$sg" \
      --iam-instance-profile Name=$PROFILE_NAME --instance-initiated-shutdown-behavior terminate \
      --metadata-options HttpTokens=required,HttpEndpoint=enabled \
      --block-device-mappings "[{\"DeviceName\":\"/dev/sda1\",\"Ebs\":{\"VolumeSize\":$vol,\"VolumeType\":\"gp3\",\"Iops\":16000,\"Throughput\":1000,\"DeleteOnTermination\":true}}]" \
      --user-data "$ud" \
      --tag-specifications "ResourceType=instance,Tags=[{Key=Name,Value=$name},{Key=Project,Value=raya-gate-aws},{Key=GateRun,Value=$run}]" \
      --query 'Instances[0].InstanceId' --output text 2>"/tmp/rg-launch-$plat.err")
    if [[ "$id" == i-* ]]; then echo "$id $reg $type"; return 0; fi
    echo "$plat: $reg: $(tail -1 "/tmp/rg-launch-$plat.err")" >&2
  done
  return 1
}

mac_instance() { aws ec2 describe-instances --filters "Name=tag:Name,Values=$1" Name=instance-state-name,Values=running --query 'Reservations[0].Instances[0].InstanceId' --output text; }

start() {
  local ref="${1:-main}" sha run
  sha=$(git ls-remote https://github.com/riptide-compute/raya.git "$ref" "refs/heads/$ref" "refs/tags/$ref" 2>/dev/null | head -1 | cut -f1)
  [[ -n "$sha" ]] || { [[ "$ref" =~ ^[0-9a-f]{40}$ ]] && sha="$ref"; }
  [[ -n "$sha" ]] || { echo "cannot resolve $ref" >&2; exit 1; }
  run="$(date -u +%Y%m%d-%H%M)-${sha:0:10}"
  echo "run $run: $ref = $sha; platforms: $PLATFORMS"
  aws s3 cp --recursive --only-show-errors "$here" "s3://$BUCKET/runs/$run/scripts/"
  s3put "runs/$run/plan.txt" "REF=$ref
SHA=$sha
RUN=$run
PLATFORMS=$PLATFORMS
SEGMENTS=${RG_SEGMENTS:-all}
STARTED=$(date -u +%FT%TZ)"
  [[ -n "${RG_EXPECT_VERSION:-}" ]] && s3put "runs/$run/expect-version" "$RG_EXPECT_VERSION"
  s3put "runs/$run/bootstrap-macos-arm64" "$BOOT_MAC"; s3put "runs/$run/bootstrap-macos-x64" "$BOOT_MAC"; s3put "runs/$run/bootstrap-linux-x64" "$BOOT_LINUX_X64"
  s3put "runs/$run/bootstrap-linux-arm64" "$BOOT_LINUX_ARM64"; s3put "runs/$run/bootstrap-windows-x64" "$BOOT_WINDOWS"
  launch_platforms "$run" "$sha"
  watch "$run"
}

# Launch and dispatch every platform of a run (also: `gate.sh add <run>` with RG_PLATFORMS naming the ones to add).
launch_platforms() {
  local run="$1" sha="$2"
  local plat
  for plat in $PLATFORMS; do
    [[ -n "$(segments_for "$plat")" ]] || continue
    case "$plat" in
      macos-*)
        local h i
        for h in $MAC_HOSTS; do
          i=$(mac_instance "$h"); [[ "$i" == None ]] && { echo "no running Mac instance named $h" >&2; continue; }
          segments_for "$plat" | aws s3 cp - "s3://$BUCKET/runs/$run/$plat/assign/$h" --only-show-errors
          dispatch_unix "$i" "$run" "$sha" "$plat" "$h"
          break   # one Mac host builds and runs every segment of a macOS platform
        done ;;
      windows-*)
        # RG_WINDOWS_HOSTS hosts, each building the tree itself and running every N-th segment (longest first)
        local n="${RG_WINDOWS_HOSTS:-1}" k
        for ((k = 1; k <= n; k++)); do
          [[ -n "${RG_WINDOWS_SHARDS:-}" && " $RG_WINDOWS_SHARDS " != *" $k "* ]] && continue
          local h="raya-gate-$plat"; ((n > 1)) && h="raya-gate-$plat-$k"
          # the assignment first: a shard no region could launch still shows as pending (gate.sh add-windows reruns it)
          segments_for "$plat" | awk -v k="$k" -v n="$n" '(NR - k) % n == 0' | aws s3 cp - "s3://$BUCKET/runs/$run/$plat/assign/$h" --only-show-errors
          local li; li=$(launch "$plat" "$run" "$h") || { echo "$h: no region could launch it (gate.sh add-windows $run $k)" >&2; continue; }
          ledger "${li%% *} $h launched for gate run $run (${li#* })"
          s3put "runs/$run/$plat/instance-$h" "$li"
        done ;;
      *)
        local li; li=$(launch "$plat" "$run") || { echo "$plat: no region could launch it" >&2; continue; }
        ledger "${li%% *} $plat launched for gate run $run (${li#* })"
        segments_for "$plat" | aws s3 cp - "s3://$BUCKET/runs/$run/$plat/assign/raya-gate-$plat" --only-show-errors
        s3put "runs/$run/$plat/instance-raya-gate-$plat" "$li" ;;
    esac
  done
  for plat in $PLATFORMS; do
    case "$plat" in macos-*) continue ;; esac
    local key
    for key in $(aws s3 ls "s3://$BUCKET/runs/$run/$plat/" | awk '$NF ~ /^instance-/ {print $NF}'); do
      local li id reg h="${key#instance-}"
      [[ -n "${RG_WINDOWS_SHARDS:-}" && " $RG_WINDOWS_SHARDS " != *" ${h##*-} "* ]] && continue
      li=$(s3get "runs/$run/$plat/$key") || continue
      read -r id reg _ <<<"$li"
      ( wait_ssm_online "$reg" "$id" >/dev/null
        if [[ $plat == windows-* ]]; then dispatch_windows "$id" "$run" "$sha" "$reg" "$h"
        else dispatch_unix "$id" "$run" "$sha" "$plat" "$h" "$reg"; fi ) &
    done
  done
  wait
}

dispatch_unix() {  # dispatch_unix <instance> <run> <sha> <plat> <host> [region]
  local i="$1" run="$2" sha="$3" plat="$4" host="$5" reg="${6:-$AWS_REGION}" W user win=0
  case "$plat" in macos-*) W=/Volumes/ephemeral0/rg-$run-$plat; user=ec2-user ;; *) W=/opt/rg; user=gate ;; esac
  [[ $plat == linux-x64 && " $PLATFORMS " == *" windows-x64 "* ]] && win=1
  local body="set -u
mkdir -p $W/scripts
export PATH=/usr/local/bin:/snap/bin:\$PATH
command -v aws >/dev/null || { if [ \$(uname) = Darwin ]; then curl -fsSL -o /tmp/AWSCLIV2.pkg https://awscli.amazonaws.com/AWSCLIV2.pkg && installer -pkg /tmp/AWSCLIV2.pkg -target /; else snap install aws-cli --classic; fi; }
aws s3 cp --recursive --only-show-errors s3://$BUCKET/runs/$run/scripts/ $W/scripts/ --region $AWS_REGION
RG_WORK=$W RG_BUCKET=$BUCKET bash $W/scripts/host.sh prep
ulimit -n 65536
sudo -u $user -H env PATH=/usr/local/bin:/snap/bin:/usr/bin:/bin:/usr/sbin:/sbin RG_WIN_SRC=$win RG_WORK=$W RG_BUCKET=$BUCKET RG_REGION=$AWS_REGION bash -c 'ulimit -n 65536; bash $W/scripts/host.sh all $run $sha $plat $host'"
  local cid; cid=$(ssm_send "$i" AWS-RunShellScript "$run" "$body" "$reg")
  ledger "$i $plat ($host): gate run $run dispatched (ssm $cid)"
}

dispatch_windows() {  # dispatch_windows <instance> <run> <sha> [region] [host]
  local i="$1" run="$2" sha="$3" reg="${4:-$AWS_REGION}" host="${5:-raya-gate-windows-x64}"
  local body="New-Item -ItemType Directory -Force C:\\rg\\scripts | Out-Null
foreach (\$o in (Get-S3Object -BucketName $BUCKET -KeyPrefix runs/$run/scripts/ -Region $AWS_REGION)) { Read-S3Object -BucketName $BUCKET -Key \$o.Key -File (Join-Path C:\\rg\\scripts (Split-Path \$o.Key -Leaf)) -Region $AWS_REGION | Out-Null }
powershell -ExecutionPolicy Bypass -File C:\\rg\\scripts\\host_windows.ps1 -Run $run -Sha $sha -HostName $host -Bucket $BUCKET -BucketRegion $AWS_REGION"
  local cid; cid=$(ssm_send "$i" AWS-RunPowerShellScript "$run" "$body" "$reg")
  ledger "$i windows-x64 ($host): gate run $run dispatched (ssm $cid)"
}

state() {  # state <run>: one line per platform/segment, and "ALL-DONE" when nothing is pending
  python3 "$here/summary.py" --bucket "$BUCKET" --run "$1" --state
}

watch() {
  local run="$1" t0 last=""
  t0=$(date +%s)
  echo "watching $run (s3://$BUCKET/runs/$run/)"
  while :; do
    local st; st="$(state "$run")"
    [[ "$st" != "$last" ]] && { echo "== $(date -u +%T)"; echo "$st"; last="$st"; }
    grep -q '^ALL-DONE' <<<"$st" && break
    sleep 60
  done
  summary "$run"
  down "$run"
}

summary() {
  python3 "$here/summary.py" --bucket "$BUCKET" --run "$1" --html "/tmp/raya-gate-$1.html"
  aws s3 cp "/tmp/raya-gate-$1.html" "s3://$BUCKET/runs/$1/summary.html" --only-show-errors --content-type text/html
  echo "summary: /tmp/raya-gate-$1.html (s3://$BUCKET/runs/$1/summary.html)"
}

down() {
  local reg ids
  for reg in $EC2_REGIONS; do
    ids=$(aws ec2 describe-instances --region "$reg" --filters "Name=tag:GateRun,Values=$1" Name=instance-state-name,Values=pending,running,stopping,stopped --query 'Reservations[].Instances[].InstanceId' --output text)
    [[ -n "$ids" ]] || continue
    # shellcheck disable=SC2086
    aws ec2 terminate-instances --region "$reg" --instance-ids $ids --query 'TerminatingInstances[].[InstanceId,CurrentState.Name]' --output text
    ledger "$ids terminated in $reg (gate run $1 done)"
  done
}

case "${1:-}" in
  watch) watch "${2:?run}" ;;
  add) run="${2:?run}"; sha=$(s3get "runs/$run/plan.txt" | sed -n 's/^SHA=//p')
       aws s3 cp --recursive --only-show-errors "$here" "s3://$BUCKET/runs/$run/scripts/"
       for p in $PLATFORMS; do s3get "runs/$run/bootstrap-$p" >/dev/null || case $p in
         macos-*) s3put "runs/$run/bootstrap-$p" "$BOOT_MAC" ;; linux-x64) s3put "runs/$run/bootstrap-$p" "$BOOT_LINUX_X64" ;;
         linux-arm64) s3put "runs/$run/bootstrap-$p" "$BOOT_LINUX_ARM64" ;; windows-x64) s3put "runs/$run/bootstrap-$p" "$BOOT_WINDOWS" ;; esac; done
       launch_platforms "$run" "$sha" ;;
  add-windows)  # add-windows <run> <shard>...: launch Windows shards that couldn't launch (same RG_WINDOWS_HOSTS)
       run="${2:?run}"; shift 2; sha=$(s3get "runs/$run/plan.txt" | sed -n 's/^SHA=//p')
       RG_WINDOWS_SHARDS="$*" PLATFORMS=windows-x64 launch_platforms "$run" "$sha" ;;
  summary) summary "${2:?run}" ;;
  down) down "${2:?run}" ;;
  state) state "${2:?run}" ;;
  -h|--help) sed -n '2,20p' "$0" ;;
  *) start "${1:-main}" ;;
esac
