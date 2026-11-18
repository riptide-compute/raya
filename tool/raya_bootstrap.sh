#!/usr/bin/env bash
# Installs the Raya SDK that builds Raya (the bootstrap) at tools/sdks/dart-sdk.
# Raya is off upstream: no toolchain is downloaded. The bootstrap is a Raya SDK built from this repository,
# kept on the Riptide SSD. After a build that should become the new bootstrap:
#   tool/raya_bootstrap.sh --save xcodebuild/ReleaseARM64/dart-sdk
# Usage: tool/raya_bootstrap.sh            # install the saved bootstrap
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
store="${RAYA_BOOTSTRAP_STORE:-/Volumes/RiptideCode/raya-bootstrap}"
if [[ "${1:-}" == "--save" ]]; then
  sdk="${2:?usage: $0 --save <built-sdk>}"
  rm -rf "$store/next" && cp -R "$sdk" "$store/next"
  rm -rf "$store/previous" && { [[ -d "$store/current" ]] && mv "$store/current" "$store/previous" || true; }
  mv "$store/next" "$store/current"
  echo "saved $("$store/current/bin/raya" --version)"
  exit 0
fi
[[ -d "$store/current" ]] || { echo "no bootstrap at $store/current (is the Riptide SSD mounted?)" >&2; exit 1; }
rm -rf "$root/tools/sdks/dart-sdk"
cp -R "$store/current" "$root/tools/sdks/dart-sdk"
echo "bootstrap: $("$root/tools/sdks/dart-sdk/bin/raya" --version)"
