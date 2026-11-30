#!/usr/bin/env bash
# Runs every runnable sample in docs/raya and checks it against the page.
#
# A runnable sample is a ```raya block preceded by a run comment:
#
#   <!-- run: raya run <flags> -->                 flags go to `raya run`
#   <!-- run: raya <vm-flags> run <flags> -->      VM flags go before `run`
#   <!-- file: NAME.ray -->                        optional: the file name the sample is saved as
#   <!-- args: world -->                           optional: arguments passed to the program
#   <!-- expect-exit: 254 -->                      optional: the exit code it must end with (default 0)
#
# When the next fenced block after the sample is a ```text block (one ```sh block, the command that
# runs it, may come between), the program's output
# (stdout and stderr) must equal it, ignoring trailing spaces and blank lines at the ends. Put
# <!-- output: partial --> with the other comments to check only that each line of the text block appears in
# the output, in order (for output with timings or addresses).
#
# Usage: tool/raya_docs_check.sh [path-to-raya] [docs-dir]   (default: raya on PATH, docs/raya).
# Exits 1 if any sample fails.
set -uo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
raya="${1:-raya}"
docs="${2:-$root/docs/raya}"
# Windows (Git Bash): python.org installs python.exe (python3 may be the Store stub), and Python needs Windows paths.
py=python3
python3 -c 'import sys' >/dev/null 2>&1 || py=python
if command -v cygpath >/dev/null 2>&1; then
  [[ "$raya" == */* ]] && raya="$(cygpath -m "$raya")"
  docs="$(cygpath -m "$docs")"
fi
exec "$py" - "$raya" "$docs" <<'PY'
import os, re, shlex, subprocess, sys, tempfile

raya, docs = sys.argv[1], sys.argv[2]
sample = re.compile(
    r'<!--\s*run:\s*raya\b(?P<pre>[^>]*?)\brun\b(?P<flags>[^>]*?)-->\s*'
    r'(?P<meta>(?:<!--\s*(?:file|args|expect-exit|output):[^>]*-->\s*)*)'
    r'```raya\n(?P<code>.*?)```', re.S)
fence = re.compile(r'^```(\S*)\n(.*?)^```', re.S | re.M)

def expected_output(text, pos):
    # The first fenced block after the sample, skipping one ```sh block (the command that runs it).
    for skipped_sh in (False, True):
        f = fence.search(text, pos)
        if not f:
            return None
        if f.group(1) == 'text':
            return f.group(2)
        if f.group(1) != 'sh' or skipped_sh:
            return None
        pos = f.end()
    return None

def norm(s):
    return '\n'.join(l.rstrip() for l in s.strip('\n').splitlines()).strip('\n')

failed = total = 0
with tempfile.TemporaryDirectory() as tmp:
    for d, _, fs in sorted(os.walk(docs)):
        for f in sorted(fs):
            if not f.endswith('.md'):
                continue
            path = os.path.join(d, f)
            text = open(path, encoding='utf-8').read()
            for i, m in enumerate(sample.finditer(text), 1):
                total += 1
                line = text.count('\n', 0, m.start()) + 1
                rel = os.path.relpath(path, docs).replace(os.sep, '/')
                meta = dict(re.findall(r'<!--\s*(file|args|expect-exit|output):\s*(.*?)\s*-->', m.group('meta')))
                name = meta.get('file', 'main.ray')
                want_exit = int(meta.get('expect-exit', '0'))
                work = os.path.join(tmp, f'{rel.replace("/", "_")[:-3]}_{i}')
                os.makedirs(work)
                open(os.path.join(work, name), 'w', encoding='utf-8', newline='').write(m.group('code'))
                cmd = [raya, *shlex.split(m.group('pre')), 'run', *shlex.split(m.group('flags')), name,
                       *shlex.split(meta.get('args', ''))]
                try:
                    p = subprocess.run(cmd, cwd=work, capture_output=True, text=True, encoding='utf-8',
                                       errors='replace', timeout=300)
                    out, code = p.stdout + p.stderr, p.returncode
                except subprocess.TimeoutExpired:
                    out, code = 'timed out after 300 s', -1
                problem, checked = None, False
                if code != want_exit:
                    problem = f'exit {code}, expected {want_exit}'
                elif (expected := expected_output(text, m.end())) is not None:
                    checked = True
                    got, want = norm(out), norm(expected)
                    if meta.get('output') == 'partial':
                        pos, lines = 0, got.splitlines()
                        for w in want.splitlines():
                            while pos < len(lines) and w.strip() not in lines[pos]:
                                pos += 1
                            if pos == len(lines):
                                problem = f'output has no line containing: {w.strip()}'
                                break
                            pos += 1
                    elif got != want:
                        problem = 'output differs from the page'
                where = f'{rel}:{line}'
                if problem:
                    failed += 1
                    print(f'FAIL {where}  ({" ".join(cmd)}): {problem}')
                    for l in out.splitlines()[:12]:
                        print('     ' + l)
                else:
                    print(f'ok   {where}' + ('' if checked else '  (exit code only)'))
print(f'{total} samples, {failed} failed')
sys.exit(1 if failed or total == 0 else 0)
PY
