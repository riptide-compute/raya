#!/usr/bin/env bash
# SP-001 guarding test: `splart` is an alias for `dart` in a built SDK.
# Usage: tool/splart_check_alias.sh <path-to-dart-sdk>
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
d="$("$sdk/bin/dart" --version 2>&1)"
s="$("$sdk/bin/splart" --version 2>&1)"
if [[ "$d" != "$s" ]]; then
  echo "FAIL: splart --version ($s) differs from dart --version ($d)" >&2
  exit 1
fi
echo "OK: splart is dart ($d)"
