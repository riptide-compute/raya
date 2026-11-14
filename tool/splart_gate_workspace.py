# Splart (SP-001): builds the gate's monorepo copy as a pub workspace of only the pure-Dart members, so packages that
# reach other members through the workspace (splart_native's golden test compiles kernels in splart_native/fixtures,
# splame_particles_native and tools/benchmarks/dart_vs_c/native) resolve as they do in the monorepo. Flutter members
# are left out (`dart pub get` can't resolve them). Members outside packages/ are APFS-cloned into the copy; nothing in
# the checkout is written.
#
# Usage: python3 -I tool/splart_gate_workspace.py <monorepo> <copy>   (copy holds packages/ and symlinks to the rest)
# Prints the pure-Dart packages/<name> directories that have a test/ directory, one per line.
import os
import re
import shutil
import subprocess
import sys

mono, copy = sys.argv[1], sys.argv[2]


def read(path):
    with open(path) as f:
        return f.read()


root = read(os.path.join(mono, 'pubspec.yaml'))
members, in_ws = [], False
for line in root.splitlines():
    if re.match(r'^workspace:\s*$', line):
        in_ws = True
        continue
    if in_ws:
        m = re.match(r'^\s+-\s+(\S+)\s*$', line)
        if m:
            members.append(m.group(1).rstrip('/'))
        elif line.strip() and not line.startswith(' ') and not line.startswith('#'):
            in_ws = False


def pure(member):
    p = os.path.join(mono, member, 'pubspec.yaml')
    return os.path.exists(p) and not re.search(r'sdk:\s*flutter', read(p))


def materialize(rel):
    """Makes copy/rel a real directory: symlinked parents become directories of symlinks, rel itself a clone."""
    parts = rel.split('/')
    for i in range(1, len(parts)):
        prefix = '/'.join(parts[:i])
        c = os.path.join(copy, prefix)
        if os.path.islink(c):
            os.unlink(c)
            os.mkdir(c)
            src = os.path.join(mono, prefix)
            for e in os.listdir(src):
                os.symlink(os.path.join(src, e), os.path.join(c, e))
    c = os.path.join(copy, rel)
    if os.path.islink(c):
        os.unlink(c)
        subprocess.run(['cp', '-c', '-R', os.path.join(mono, rel), c], check=True)


keep = [m for m in members if pure(m)]
for m in keep:
    if not m.startswith('packages/'):
        materialize(m)
# Stale resolution state from the checkout (members' .dart_tool point at the real workspace root).
for m in keep:
    d = os.path.join(copy, m)
    shutil.rmtree(os.path.join(d, '.dart_tool'), ignore_errors=True)
    for f in ('pubspec.lock', 'pubspec_overrides.yaml'):
        if os.path.exists(os.path.join(d, f)):
            os.remove(os.path.join(d, f))

env = re.search(r'^environment:\n((?:[ \t]+.*\n)+)', root + '\n', re.M)
with open(os.path.join(copy, 'pubspec.yaml'), 'w') as f:
    f.write('name: _splart_gate_workspace\npublish_to: none\n')
    f.write('environment:\n' + (env.group(1) if env else '  sdk: ">=3.10.0 <4.0.1"\n'))
    f.write('workspace:\n' + ''.join(f'  - {m}\n' for m in keep))
lock = os.path.join(mono, 'pubspec.lock')
if os.path.exists(lock):
    shutil.copy(lock, os.path.join(copy, 'pubspec.lock'))

for m in keep:
    if re.fullmatch(r'packages/[^/]+', m) and os.path.isdir(os.path.join(copy, m, 'test')):
        print(os.path.join(copy, m))
