#!/usr/bin/env python3
"""Can Raya's DEPS be fetched from public sources? Lists, checks and rewrites to public sources.

    python3 tool/raya_public_deps.py list              every git and CIPD dependency, with its public source
    python3 tool/raya_public_deps.py check [-j 8]      fetch each git pin and resolve each CIPD pin from the public
                                                       servers; writes raya-public-deps.json; exit 1 if any default
                                                       (unconditional) dependency is not publicly available
    python3 tool/raya_public_deps.py rewrite OUT       DEPS with the store URLs replaced by the public upstream ones

DEPS pins every git dependency to its public source. A checkout that `tools/riptide deps mirror --rewrite` pointed at
a local store (`riptide_deps_git`, under $RIPTIDE_DEPS_STORE) has store URLs instead; `rewrite` turns them back.
PUBLIC maps each store repository to its upstream URL (DEPS base: upstream 3.13.7).
"""
import concurrent.futures
import json
import os
import subprocess
import sys
import tempfile
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
STORE_VAR = "riptide_deps_git"
CHROMIUM = "https://chromium.googlesource.com"
PUBLIC = {
    "binaryen.git": CHROMIUM + "/external/github.com/WebAssembly/binaryen.git",
    "boringssl.git": "https://boringssl.googlesource.com/boringssl.git",
    "browser-compat-data.git": CHROMIUM + "/external/github.com/mdn/browser-compat-data",
    "clang-format.git": CHROMIUM + "/chromium/llvm-project/cfe/tools/clang-format.git",
    "cpu_features.git": CHROMIUM + "/external/github.com/google/cpu_features.git",
    "emsdk.git": "https://dart.googlesource.com/external/github.com/emscripten-core/emsdk.git",
    "icu.git": CHROMIUM + "/chromium/deps/icu.git",
    "jinja2.git": CHROMIUM + "/chromium/src/third_party/jinja2.git",
    "libc.git": "https://llvm.googlesource.com/llvm-project/libc",
    "libcxx.git": "https://llvm.googlesource.com/llvm-project/libcxx",
    "libcxxabi.git": "https://llvm.googlesource.com/llvm-project/libcxxabi",
    "markupsafe.git": CHROMIUM + "/chromium/src/third_party/markupsafe.git",
    "perfetto.git": CHROMIUM + "/external/github.com/google/perfetto",
    "ply.git": CHROMIUM + "/chromium/src/third_party/ply.git",
    "webcore.git": "https://dart.googlesource.com/webcore.git",
    "zlib.git": CHROMIUM + "/chromium/src/third_party/zlib.git",
}
CIPD = "https://chrome-infra-packages.appspot.com/prpc/cipd.Repository/ResolveVersion"


def load_deps(path):
    src = open(path).read()
    scope = {}
    exec(compile(src, path, "exec"), {"Var": lambda n: "{%s}" % n, "Str": str, "__builtins__": {}}, scope)
    v = dict(scope.get("vars", {}))
    return scope, v


def fmt(s, v):
    for _ in range(5):
        for k, x in v.items():
            if isinstance(x, str): s = s.replace("{%s}" % k, x)
    return s


def public_url(url):
    store = "{%s}/" % STORE_VAR
    if url.startswith(store):
        name, at, rev = url[len(store):].partition("@")
        return (PUBLIC[name] + at + rev if name in PUBLIC else None), name
    return url, None


def deps(path=os.path.join(ROOT, "DEPS"), host="linux-amd64"):
    scope, v = load_deps(path)
    out = []
    for p, d in scope.get("deps", {}).items():
        cond = d.get("condition", "") if isinstance(d, dict) else ""
        p = fmt(p, v)
        if isinstance(d, dict) and d.get("dep_type") == "cipd":
            for pk in d["packages"]:
                name = fmt(pk["package"], v).replace("${{platform}}", host).replace("${platform}", host)
                out.append({"kind": "cipd", "path": p, "package": name, "version": fmt(pk["version"], v), "condition": cond})
            continue
        raw = d["url"] if isinstance(d, dict) else d
        url, store_name = public_url(raw)
        url = fmt(url, v) if url else None
        base, _, rev = (url or "").rpartition("@") if url and "@" in url else (url, "", "")
        if url and "@" not in url:
            base = url
        out.append({"kind": "git", "path": p, "url": base or None, "rev": rev or None, "store": store_name,
                    "raw": fmt(raw, v), "condition": cond})
    return out


def check_git(d):
    if not d["url"]:
        return dict(d, ok=False, why="no public mapping for store repository " + str(d["store"]))
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(["git", "init", "-q", "--bare", t], check=True)
        r = subprocess.run(["git", "-C", t, "fetch", "-q", "--depth", "1", d["url"], d["rev"] or "HEAD"],
                           capture_output=True, text=True, timeout=900)
    return dict(d, ok=r.returncode == 0, why=r.stderr.strip()[-300:])


def check_cipd(d):
    body = json.dumps({"package": d["package"], "version": d["version"]}).encode()
    req = urllib.request.Request(CIPD, body, {"Content-Type": "application/json", "Accept": "application/json"})
    try:
        txt = urllib.request.urlopen(req, timeout=60).read().decode()
        inst = json.loads(txt.split("\n", 1)[1] if txt.startswith(")]}'") else txt)
        return dict(d, ok=True, why=(inst.get("instance") or inst).get("instanceId", ""))
    except Exception as e:  # noqa: BLE001
        return dict(d, ok=False, why=f"{type(e).__name__}: {e}"[:300])


def main():
    a = sys.argv[1:] or ["list"]
    if a[0] == "list":
        for d in deps():
            print(json.dumps(d))
        return 0
    if a[0] == "rewrite":
        src = open(os.path.join(ROOT, "DEPS")).read()
        for name, url in PUBLIC.items():
            src = src.replace(f"Var('{STORE_VAR}') + '/{name}'", repr(url))
        open(a[1], "w").write(src)
        left = src.count(f"Var('{STORE_VAR}')")
        print(f"wrote {a[1]}; store references left: {left}")
        return 1 if left else 0
    if a[0] == "check":
        jobs = int(a[a.index("-j") + 1]) if "-j" in a else 8
        hosts = ["linux-amd64", "mac-arm64", "windows-amd64"]
        items, seen = [], set()
        for h in hosts:
            for d in deps(host=h):
                k = json.dumps({x: d.get(x) for x in ("kind", "path", "url", "rev", "package", "version")}, sort_keys=True)
                if k not in seen: seen.add(k); items.append(d)
        with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
            res = list(ex.map(lambda d: check_git(d) if d["kind"] == "git" else check_cipd(d), items))
        bad_default = [r for r in res if not r["ok"] and not r["condition"]]
        bad_cond = [r for r in res if not r["ok"] and r["condition"]]
        json.dump(res, open("raya-public-deps.json", "w"), indent=1)
        print(f"{len(res)} pins: {sum(r['ok'] for r in res)} public, {len(bad_default)} unconditional missing, "
              f"{len(bad_cond)} conditional missing")
        for r in bad_default + bad_cond:
            print(f"MISSING{' (conditional: ' + r['condition'] + ')' if r['condition'] else ''} {r['kind']} {r['path']} "
                  f"{r.get('url') or r.get('package')}@{r.get('rev') or r.get('version')}: {r['why']}")
        store = [r for r in res if r.get("store")]
        print(f"store repositories: {len(store)}, all public at the pinned revision: {all(r['ok'] for r in store)}")
        return 1 if bad_default else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
