#!/usr/bin/env bash
# Runs every runnable sample in docs/raya: each ```raya block preceded by <!-- run: raya run <flags> -->.
# Usage: tool/raya_docs_check.sh [path-to-raya]   (default: raya on PATH). Exits 1 if any sample fails.
set -uo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"; raya="${1:-raya}"; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 - "$root/docs/raya" "$tmp" <<'PY'
import os, re, sys
docs, out = sys.argv[1], sys.argv[2]; n = 0
for d, _, fs in os.walk(docs):
    for f in sorted(fs):
        if not f.endswith('.md'): continue
        text = open(os.path.join(d, f)).read()
        for m in re.finditer(r'<!--\s*run:\s*raya run([^>]*?)-->\s*```raya\n(.*?)```', text, re.S):
            n += 1; name = f"{os.path.relpath(os.path.join(d, f), docs).replace('/', '_')[:-3]}_{n}"
            os.makedirs(os.path.join(out, name)); open(os.path.join(out, name, 'main.ray'), 'w').write(m.group(2))
            open(os.path.join(out, name, 'flags'), 'w').write(m.group(1).strip())
print(n, 'samples')
PY
fail=0
for d in "$tmp"/*/; do
  flags=$(cat "$d/flags")
  if (cd "$d" && $raya run $flags main.ray >"$d/out" 2>&1); then echo "ok   $(basename "$d")"; else echo "FAIL $(basename "$d")"; sed 's/^/     /' "$d/out" | head -8; fail=1; fi
done
exit $fail
