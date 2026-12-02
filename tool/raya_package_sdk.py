#!/usr/bin/env python3
# Copyright (c) 2026, Samario Torres / Riptide. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be found in the LICENSE file.
"""Stages a built SDK as a Raya release SDK: the folder users get in raya-<version>-<os>-<arch>.zip.

    tool/raya_package_sdk.py <built sdk dir> <stage dir> [--runtime-lib <libraya_runtime>]
    tool/raya_package_sdk.py --restore-build-names <sdk>    (a release SDK as the build's bootstrap)
    tool/raya_package_sdk.py --add-release-names <sdk> [--stamp <file>]   (sdk/BUILD.gn: a build's SDK)

The build (GN) keeps its upstream output names, out/<cfg>/dart-sdk with bin/dart, dartvm and dartaotruntime, because
embedders (Evelyn's engine) build Raya from source and expect them. The build also gives bin/'s runtimes and
snapshots their release names next to the upstream ones (--add-release-names: symlinks, hard links or copies on
Windows), because `raya pub` rewrites downloaded packages to look up the release names (pkg/raya_convert,
sdkFileNameFor). This step gives the release its own names only:

    raya-sdk/                      (was dart-sdk/)
      bin/raya[.exe]               the raya CLI (native; replaces the shell alias and bin/dart)
      bin/rayavm[.exe]             the JIT VM (was dartvm)
      bin/rayaaotruntime[.exe]     the AOT runtime (was dartaotruntime)
      bin/snapshots/*.snapshot     no ".dart" in any name (rayaReleaseName below); raya2js_aot.snapshot is the
                                   JavaScript compiler
      lib/_internal/raya2js_*.dill, raya2wasm_*.dill   the web compilers' platforms (were dart2js_*, dart2wasm_*)
      lib/dev_compiler/web/raya_stack_trace_mapper.js  (was dart_stack_trace_mapper.js)

The SDK's own lookups (pkg/dart2native/lib/sdk.ray rayaReleaseName, runtime/bin/dartdev.cc, runtime/bin/dfe.cc,
pkg/dds, sdk/lib/_internal/vm/bin/vmservice_server.ray, pkg/compiler's platform dill) try these names first and the
upstream names second, so both layouts work. The JavaScript libraries' own folders (lib/html/raya2js/, ...) carry
Raya names in the source tree itself (sdk/lib). DevTools (a prebuilt web app under bin/resources/devtools) is left out of the release.
"""
import argparse
import os
import shutil
import sys

STAGE_NAME = 'raya-sdk'

# Keep in sync with rayaReleaseName in pkg/dart2native/lib/sdk.ray.
_PREFIXES = [
    ('dart_tooling_daemon', 'tooling_daemon'),
    ('dart2js', 'raya2js'),
    ('dart2wasm_product', 'raya_to_wasm'),
    ('dart2wasm', 'raya2wasm'),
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


def restore_build_names(sdk):
    """Gives a release SDK used as the build's bootstrap (tools/sdks/dart-sdk) the build's names too.

    GN's prebuilt actions (build/dart/dart_action.gni) run tools/sdks/dart-sdk/bin/dart and dartaotruntime with the
    upstream snapshot names; this adds those names next to the release ones (symlinks, or copies on Windows)."""
    b = os.path.join(sdk, 'bin')
    win = os.path.exists(os.path.join(b, 'raya.exe'))
    exe = '.exe' if win else ''

    def link(new, old):
        n, o = os.path.join(b, new), os.path.join(b, old)
        if os.path.lexists(n) and not os.path.lexists(o):
            if win:
                shutil.copy2(n, o)
            else:
                os.symlink(os.path.basename(n), o)

    link('raya' + exe, 'dart' + exe)
    for old in ('dartvm', 'dartaotruntime'):
        link(raya_release_name(old) + exe, old + exe)
    snaps = os.path.join(b, 'snapshots')
    if os.path.isdir(snaps):
        # every upstream name whose release name is present (or the 0.4.0 name of the JavaScript compiler)
        names = set(os.listdir(snaps))
        for up in _UPSTREAM_SNAPSHOTS:
            for r in (raya_release_name(up), _legacy_release_name(up)):
                if r in names and up not in names:
                    link(os.path.join('snapshots', r), os.path.join('snapshots', up))
                    names.add(up)
    internal = os.path.join(sdk, 'lib', '_internal')
    if os.path.isdir(internal):
        names = set(os.listdir(internal))
        for up in _UPSTREAM_INTERNAL:
            r = raya_release_name(up)
            n, o = os.path.join(internal, r), os.path.join(internal, up)
            if r in names and up not in names:
                if win:
                    shutil.copy2(n, o)
                else:
                    os.symlink(r, o)
    mapper = os.path.join(sdk, 'lib', 'dev_compiler', 'web')
    if os.path.exists(os.path.join(mapper, _MAPPER[1])) and not os.path.lexists(os.path.join(mapper, _MAPPER[0])):
        if win:
            shutil.copy2(os.path.join(mapper, _MAPPER[1]), os.path.join(mapper, _MAPPER[0]))
        else:
            os.symlink(_MAPPER[1], os.path.join(mapper, _MAPPER[0]))


def _release_named_files(sdk):
    """(dir, upstream name) for every file in the build SDK's bin/ and bin/snapshots/ whose release name differs:
    the runtimes (dartvm, dartaotruntime, dartaotruntime_<sanitizer>, with .exe) and the snapshots."""
    b = os.path.join(sdk, 'bin')
    for f in sorted(os.listdir(b)) if os.path.isdir(b) else []:
        stem = f[:-4] if f.endswith('.exe') else f
        if (stem in ('dartvm', 'dartaotruntime') or (stem.startswith('dartaotruntime_') and '.' not in stem)) \
                and os.path.isfile(os.path.join(b, f)):
            yield b, f
    snaps = os.path.join(b, 'snapshots')
    for f in sorted(os.listdir(snaps)) if os.path.isdir(snaps) else []:
        if raya_release_name(f) != f and os.path.isfile(os.path.join(snaps, f)):
            yield snaps, f


def add_release_names(sdk):
    """Gives a build's SDK (out/<cfg>/dart-sdk) the release names of its runtimes and snapshots too, next to the
    upstream names: a relative symlink, or on Windows a hard link (a copy where that fails). Idempotent; a regular
    file already under a release name is kept on POSIX."""
    win = os.name == 'nt'
    for d, up in _release_named_files(sdk):
        rel = raya_release_name(up)
        o, n = os.path.join(d, up), os.path.join(d, rel)
        if os.path.islink(n):
            if os.readlink(n) == up:
                continue
            os.remove(n)
        elif os.path.lexists(n):
            if not win or os.path.samefile(o, n):
                continue
            os.remove(n)  # a stale hard link or copy of an older build's file
        if not win:
            os.symlink(up, n)
            continue
        try:
            os.link(o, n)
        except OSError:
            shutil.copy2(o, n)


def _legacy_release_name(name):
    """The JavaScript compiler's snapshot name in Raya 0.4.0 and earlier (raya_to_js_aot.snapshot)."""
    r = raya_release_name(name)
    return 'raya_to_js' + r[len('raya2js'):] if r.startswith('raya2js') else r


# Upstream names in lib/_internal (sdk/BUILD.gn) that the release renames (raya_release_name).
_UPSTREAM_INTERNAL = [
    'dart2js_platform.dill', 'dart2js_server_platform.dill', 'dart2wasm_platform.dill', 'dart2wasm_outline.dill',
    'dart2wasm_js_compatibility_platform.dill', 'dart2wasm_js_compatibility_outline.dill',
    'dart2wasm_standalone_platform.dill', 'dart2wasm_standalone_outline.dill',
]

# The DDC stack trace mapper in lib/dev_compiler/web: (upstream name, release name).
_MAPPER = ('dart_stack_trace_mapper.js', 'raya_stack_trace_mapper.js')


# Upstream snapshot names in bin/snapshots (sdk/BUILD.gn), for restore_build_names.
_UPSTREAM_SNAPSHOTS = [
    'analysis_server.dart.snapshot', 'analysis_server_aot.dart.snapshot', 'dart2bytecode.dart.snapshot',
    'dart2bytecode.snapshot', 'dart2js_aot.dart.snapshot', 'dart2wasm_product.snapshot',
    'dart_tooling_daemon_aot.dart.snapshot', 'dartdev_aot.dart.snapshot', 'dartdevc.dart.snapshot',
    'dartdevc_aot.dart.snapshot', 'dds_aot.dart.snapshot', 'frontend_server_aot.dart.snapshot',
    'gen_kernel_aot.dart.snapshot', 'kernel-service.dart.snapshot', 'kernel_worker_aot.dart.snapshot',
]


def main():
    if len(sys.argv) == 3 and sys.argv[1] == '--restore-build-names':
        restore_build_names(os.path.abspath(sys.argv[2]))
        return
    if len(sys.argv) >= 3 and sys.argv[1] == '--add-release-names':
        ap = argparse.ArgumentParser()
        ap.add_argument('--add-release-names', dest='sdk', required=True)
        ap.add_argument('--stamp', default=None)
        a = ap.parse_args()
        add_release_names(os.path.abspath(a.sdk))
        if a.stamp:
            with open(a.stamp, 'w') as f:
                f.write('')
        return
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
    # dartvm, dartaotruntime and the sanitizer runtimes (dartaotruntime_asan, ...), with .sym/.pdb
    for f in sorted(os.listdir(b)):
        if f.startswith(('dartvm', 'dartaotruntime')):
            mv(f, raya_release_name(f))
    # The Windows import library of the JIT VM (for native extensions linked against the VM's Dart_* API) names the
    # executable its imports load from: rayavm.exe now. Every name in it ("dartvm.exe", __IMPORT_DESCRIPTOR_dartvm,
    # dartvm_NULL_THUNK_DATA) is rewritten in place; "rayavm" has the same length, so no offset or size changes, and
    # the symbol table's sort order stays the same.
    vmlib = os.path.join(b, 'rayavm.lib')
    if os.path.exists(vmlib):
        with open(vmlib, 'rb') as f:
            data = f.read()
        if b'dartvm' in data:
            data = data.replace(b'dartvm', b'rayavm').replace(b'DARTVM', b'RAYAVM')
            with open(vmlib, 'wb') as f:
                f.write(data)
        if b'rayavm.exe' not in data.lower():
            sys.exit('bin/rayavm.lib names no rayavm.exe')
    snaps = os.path.join(b, 'snapshots')
    if os.path.isdir(snaps):
        for f in sorted(os.listdir(snaps)):
            n = raya_release_name(f)
            if n != f:
                os.replace(os.path.join(snaps, f), os.path.join(snaps, n))  # over the build's link of that name
    # lib/_internal: the web compilers' platform files (dart2js_platform.dill -> raya2js_platform.dill, ...)
    internal = os.path.join(dst, 'lib', '_internal')
    if os.path.isdir(internal):
        for f in sorted(os.listdir(internal)):
            n = raya_release_name(f)
            if n != f and f in _UPSTREAM_INTERNAL:
                os.rename(os.path.join(internal, f), os.path.join(internal, n))
    mapper = os.path.join(dst, 'lib', 'dev_compiler', 'web')
    if os.path.exists(os.path.join(mapper, _MAPPER[0])):
        os.rename(os.path.join(mapper, _MAPPER[0]), os.path.join(mapper, _MAPPER[1]))
    rm('bin/resources/devtools')
    res = os.path.join(b, 'resources')
    if os.path.isdir(res) and not os.listdir(res):
        os.rmdir(res)
    rm('dartdoc_options.yaml')
    if a.runtime_lib:
        shutil.copy2(a.runtime_lib, os.path.join(dst, 'lib', '_internal'))

    # What a user sees: the folder, bin/, include/ (the C API: raya_*.h only), lib/ and the root files. Nothing there
    # may carry the upstream names.
    seen = [STAGE_NAME] + sorted(os.listdir(dst))
    for top in (b, os.path.join(dst, 'include'), os.path.join(dst, 'lib')):
        for root, dirs, files in os.walk(top):
            seen += [os.path.relpath(os.path.join(root, x), dst) for x in dirs + files]
    bad = [x for x in seen if any(w in x.lower() for w in ('dart', 'flutter', 'google'))]
    if bad:
        sys.exit('upstream names left in the release layout:\n  ' + '\n  '.join(bad))
    if not os.path.exists(os.path.join(b, 'raya' + exe)):
        sys.exit('no bin/raya%s' % exe)
    print(dst)


if __name__ == '__main__':
    main()
