#!/usr/bin/env bash
# SP-001 guarding test: `raya` is the CLI of a built SDK. In a build tree (out/<cfg>/dart-sdk) bin/raya is an alias for
# bin/dart; in a release SDK (raya-sdk, tool/raya_package_sdk.py) bin/raya is the native CLI and there is no bin/dart.
# Usage: tool/raya_check_alias.sh <sdk>
set -euo pipefail
sdk="${1:?usage: $0 <sdk>}"
s="$("$sdk/bin/raya" --version 2>&1)"
if [[ -e "$sdk/bin/dart" || -e "$sdk/bin/dart.exe" ]]; then
  d="$("$sdk/bin/dart" --version 2>&1)"
  if [[ "$d" != "$s" ]]; then
    echo "FAIL: raya --version ($s) differs from the build's CLI ($d)" >&2
    exit 1
  fi
  echo "OK: raya is the build's CLI ($s)"
else
  for b in rayavm rayaaotruntime; do
    [[ -e "$sdk/bin/$b" || -e "$sdk/bin/$b.exe" ]] || { echo "FAIL: release SDK has no bin/$b" >&2; exit 1; }
  done
  [[ "$s" == Raya\ * ]] || { echo "FAIL: raya --version: $s" >&2; exit 1; }
  echo "OK: release SDK, raya is the native CLI ($s)"
fi
