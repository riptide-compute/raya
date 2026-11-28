#!/usr/bin/env bash
# Builds the Raya SDK for this machine (release) and prints where it is.
# Usage: tool/raya_build.sh [extra tools/build.py arguments]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
case "$(uname -s)-$(uname -m)" in
  Darwin-arm64) out=xcodebuild/ReleaseARM64; arch=arm64 ;;
  Darwin-x86_64) out=xcodebuild/ReleaseX64; arch=x64 ;;
  Linux-aarch64) out=out/ReleaseARM64; arch=arm64 ;;
  Linux-x86_64) out=out/ReleaseX64; arch=x64 ;;
  *) echo "raya_build: unsupported platform $(uname -s)-$(uname -m)" >&2; exit 1 ;;
esac
cd "$root"
./tools/build.py --mode release --arch "$arch" create_sdk runtime "$@"
sdk="$root/$out/dart-sdk"
echo "Raya SDK: $sdk"
"$sdk/bin/raya" --version
