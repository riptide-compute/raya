#!/usr/bin/env bash
# Installs the Raya SDK that builds Raya (the bootstrap) at tools/sdks/dart-sdk.
# The bootstrap is a Raya SDK: a released one (--download), or one built from this repository and saved in the
# bootstrap store, $RAYA_BOOTSTRAP_STORE (default: $XDG_CACHE_HOME/raya-bootstrap, else ~/.cache/raya-bootstrap).
# After a build that should become the new bootstrap:
#   tool/raya_bootstrap.sh --save xcodebuild/ReleaseARM64/dart-sdk
# Usage: tool/raya_bootstrap.sh            # install the saved bootstrap
#        tool/raya_bootstrap.sh --download [version]   # download a released Raya SDK (no local store needed)
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
store="${RAYA_BOOTSTRAP_STORE:-${XDG_CACHE_HOME:-$HOME/.cache}/raya-bootstrap}"
if [[ "${1:-}" == "--download" ]]; then
  os=$(uname -s | tr '[:upper:]' '[:lower:]'); [[ "$os" == darwin ]] && os=macos
  arch=$(uname -m); case "$arch" in arm64|aarch64) arch=arm64 ;; x86_64|amd64) arch=x64 ;; esac
  # Release tags are v<version> (raya-<version> before 0.4.0); the zips are raya-<version>-<os>-<arch>.zip.
  api=https://api.github.com/repos/riptide-compute/raya/releases
  if [[ -n "${2:-}" ]]; then
    ver=${2#v}; ver=${ver#raya-}; tag=""
    for t in "v$ver" "raya-$ver"; do curl -fsSL -o /dev/null "$api/tags/$t" 2>/dev/null && { tag=$t; break; }; done
  else
    tag=$(curl -fsSL "$api/latest" | sed -n 's/.*"tag_name": *"\([^"]*\)".*/\1/p' | head -n1); ver=${tag#v}; ver=${ver#raya-}
  fi
  [[ -n "$tag" ]] || { echo "no Raya release ${2:-} found" >&2; exit 1; }
  asset="raya-$ver-$os-$arch.zip"; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
  curl -fSL "https://github.com/riptide-compute/raya/releases/download/$tag/$asset" -o "$tmp/$asset"
  # release zips hold raya-sdk/ (0.4.0 on; dart-sdk/ before); the build keeps its bootstrap at tools/sdks/dart-sdk
  rm -rf "$root/tools/sdks/dart-sdk" && mkdir -p "$root/tools/sdks" && (cd "$tmp" && unzip -q "$asset")
  zsdk="$tmp/raya-sdk"; [[ -d "$zsdk" ]] || zsdk="$tmp/dart-sdk"
  mv "$zsdk" "$root/tools/sdks/dart-sdk"
  python3 "$root/tool/raya_package_sdk.py" --restore-build-names "$root/tools/sdks/dart-sdk"
  echo "bootstrap: $("$root/tools/sdks/dart-sdk/bin/raya" --version)"
  exit 0
fi
if [[ "${1:-}" == "--save" ]]; then
  sdk="${2:?usage: $0 --save <built-sdk>}"
  mkdir -p "$store" && rm -rf "$store/next" && cp -R "$sdk" "$store/next"
  rm -rf "$store/previous" && { [[ -d "$store/current" ]] && mv "$store/current" "$store/previous" || true; }
  mv "$store/next" "$store/current"
  echo "saved $("$store/current/bin/raya" --version)"
  exit 0
fi
[[ -d "$store/current" ]] || { echo "no bootstrap at $store/current: run $0 --download, or set RAYA_BOOTSTRAP_STORE" >&2; exit 1; }
rm -rf "$root/tools/sdks/dart-sdk"
cp -R "$store/current" "$root/tools/sdks/dart-sdk"
python3 "$root/tool/raya_package_sdk.py" --restore-build-names "$root/tools/sdks/dart-sdk"
echo "bootstrap: $("$root/tools/sdks/dart-sdk/bin/raya" --version)"
