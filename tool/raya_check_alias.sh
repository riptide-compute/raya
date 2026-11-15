#!/usr/bin/env bash
# SP-001 guarding test: `raya` is an alias for `dart` in a built SDK.
# Usage: tool/raya_check_alias.sh <path-to-dart-sdk>
set -euo pipefail
sdk="${1:?usage: $0 <dart-sdk>}"
d="$("$sdk/bin/dart" --version 2>&1)"
s="$("$sdk/bin/raya" --version 2>&1)"
if [[ "$d" != "$s" ]]; then
  echo "FAIL: raya --version ($s) differs from dart --version ($d)" >&2
  exit 1
fi
echo "OK: raya is dart ($d)"
