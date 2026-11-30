#!/usr/bin/env python3
# Copyright (c) 2026, Samario Torres / Riptide. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be found in the LICENSE file.
"""Stages a built SDK as a Raya release SDK: the folder users get in raya-<version>-<os>-<arch>.zip.

    tool/raya_package_sdk.py <built sdk dir> <stage dir> [--runtime-lib <libraya_runtime>]

The build (GN) keeps its upstream output names, out/<cfg>/dart-sdk with bin/dart, dartvm and dartaotruntime, because
embedders (Evelyn's engine) build Raya from source and expect them. This step gives the release its own names:

    raya-sdk/                      (was dart-sdk/)
      bin/raya[.exe]               the raya CLI (native; replaces the shell alias and bin/dart)
      bin/rayavm[.exe]             the JIT VM (was dartvm)
      bin/rayaaotruntime[.exe]     the AOT runtime (was dartaotruntime)
      bin/snapshots/*.snapshot     no ".dart" in any name (rayaReleaseName below)

The SDK's own lookups (pkg/dart2native/lib/sdk.ray rayaReleaseName, runtime/bin/dartdev.cc, runtime/bin/dfe.cc,
pkg/dds, sdk/lib/_internal/vm/bin/vmservice_server.ray) try these names first and the upstream names second, so both
layouts work. DevTools (a prebuilt web app under bin/resources/devtools) is left out of the release.
"""
import argparse
import os
import shutil
import sys

STAGE_NAME = 'raya-sdk'

# Keep in sync with rayaReleaseName in pkg/dart2native/lib/sdk.ray.
_PREFIXES = [
    ('dart_tooling_daemon', 'tooling_daemon'),
    ('dart2js', 'raya_to_js'),
    ('dart2wasm_product', 'raya_to_wasm'),
    ('dart2bytecode', 'raya_to_bytecode'),
    ('dartdevc', 'raya_devc'),
    ('dartdev_aot', 'raya_cli_aot'),
    ('dartaotruntime', 'rayaaotruntime'),
    ('dartvm', 'rayavm'),
]


def raya_release_name(name):
    if name.endswith('.dart.snapshot'):
        name = name[:-len('.dart.snapshot')] + '.snapshot'
    for old, new in _PREFIXES:
        if name.startswith(old):
            return new + name[len(old):]
    return name


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('sdk')
    ap.add_argument('stage')
    ap.add_argument('--runtime-lib', default=None)
    a = ap.parse_args()
    src = os.path.abspath(a.sdk)
    if not os.path.isdir(os.path.join(src, 'bin')):
        sys.exit('not an SDK: %s' % src)
    os.makedirs(a.stage, exist_ok=True)
    dst = os.path.join(os.path.abspath(a.stage), STAGE_NAME)
    if os.path.exists(dst):
        shutil.rmtree(dst)
    shutil.copytree(src, dst, symlinks=True)
    b = os.path.join(dst, 'bin')
    win = os.path.exists(os.path.join(b, 'dart.exe'))
    exe = '.exe' if win else ''

    def rm(rel):
        p = os.path.join(dst, rel)
        if os.path.isdir(p) and not os.path.islink(p):
            shutil.rmtree(p)
        elif os.path.lexists(p):
            os.remove(p)

    def mv(old, new):
        o, n = os.path.join(b, old), os.path.join(b, new)
        if os.path.lexists(o):
            if os.path.lexists(n):
                os.remove(n)
            os.rename(o, n)

    # bin/raya: the native CLI. On Windows raya.exe is already a copy of dart.exe; elsewhere bin/raya is a shell
    # alias that execs bin/dart.
    if win:
        rm('bin/dart.exe')
        for ext in ('.pdb', '.sym'):
            mv('dart' + ext, 'raya' + ext)
    else:
        rm('bin/raya')
        mv('dart', 'raya')
        mv('dart.sym', 'raya.sym')
    for f in ('dart.bat', 'dart2js', 'dart2js.bat', 'dart2js_developer', 'dart2js_developer.bat'):
        rm('bin/' + f)
    for old in ('dartvm', 'dartaotruntime'):
        for ext in (exe, '.sym', '.pdb'):
            mv(old + ext, raya_release_name(old) + ext)
    snaps = os.path.join(b, 'snapshots')
    if os.path.isdir(snaps):
        for f in sorted(os.listdir(snaps)):
            n = raya_release_name(f)
            if n != f:
                os.rename(os.path.join(snaps, f), os.path.join(snaps, n))
    rm('bin/resources/devtools')
    res = os.path.join(b, 'resources')
    if os.path.isdir(res) and not os.listdir(res):
        os.rmdir(res)
    rm('dartdoc_options.yaml')
    if a.runtime_lib:
        shutil.copy2(a.runtime_lib, os.path.join(dst, 'lib', '_internal'))

    # What a user sees: the folder, bin/ and the root files. Nothing there may carry the upstream names.
    seen = [STAGE_NAME] + sorted(os.listdir(dst))
    for root, dirs, files in os.walk(b):
        seen += [os.path.relpath(os.path.join(root, x), dst) for x in dirs + files]
    bad = [x for x in seen if any(w in x.lower() for w in ('dart', 'flutter', 'google'))]
    if bad:
        sys.exit('upstream names left in the release layout:\n  ' + '\n  '.join(bad))
    if not os.path.exists(os.path.join(b, 'raya' + exe)):
        sys.exit('no bin/raya%s' % exe)
    print(dst)


if __name__ == '__main__':
    main()
