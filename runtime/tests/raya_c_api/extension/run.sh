#!/usr/bin/env bash
# Copyright (c) 2026, Riptide. Please see the AUTHORS file
# for details. All rights reserved. Use of this source code is governed by a
# BSD-style license that can be found in the LICENSE file.
#
# End to end on a built or released SDK: a native extension compiled with only
# the SDK's include/ folder (raya_*.h, raya_api_dl.c), loaded by a Raya program
# through raya:ffi under the JIT VM (raya run) and as an AOT executable
# (raya compile exe).
#   runtime/tests/raya_c_api/extension/run.sh <sdk dir>
# CC: the C compiler (default: clang, then cc). Windows (Git Bash): clang with
# the MSVC libraries; the extension there uses the _DL calls only (a DLL linked
# against bin/rayavm.lib binds to rayavm.exe, so it can't load into an AOT
# executable), and the check is that rayavm.lib imports the Raya_* names.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
sdk=$(cd "${1:?usage: run.sh <sdk dir>}" && pwd)
inc="$sdk/include"
exe=""; os=$(uname -s)
case "$os" in MINGW*|MSYS*|CYGWIN*) os=windows; exe=.exe ;; esac
raya="$sdk/bin/raya$exe"
cc=${CC:-$(command -v clang || command -v cc)}
fails=0
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; fails=$((fails + 1)); }

# 1. include/ holds Raya's C API and nothing else.
left=$(cd "$inc" && find . -type f | sort)
other=$(echo "$left" | grep -v -E '^\./(raya_[a-z_]+\.(h|c)|internal/raya_api_dl_impl\.h)$' || true)
if [[ -z "$other" ]]; then ok "include/ has only Raya's C API: $(echo $left | tr '\n' ' ')"; else bad "include/ also has: $other"; fi
if grep -l -i -E 'dart_|dart\.h' -r "$inc" >/dev/null 2>&1; then
  bad "include/ files name upstream headers or symbols: $(grep -l -i -E 'dart_|dart\.h' -r "$inc" | tr '\n' ' ')"
else ok "no include/ file names an upstream header or Dart_ symbol"; fi

# 2. The runtimes export the Raya_* names (aliases of the VM's functions).
nmtool=$(command -v llvm-nm || command -v nm || true)
if [[ $os == windows ]]; then
  n=$(grep -a -o 'Raya_[A-Za-z0-9_]*' "$sdk/bin/rayavm.lib" 2>/dev/null | sort -u | wc -l | tr -d ' ')
  if [[ $n -gt 300 ]] && grep -a -q 'Raya_NewInteger' "$sdk/bin/rayavm.lib"; then ok "bin/rayavm.lib imports $n Raya_* names"
  else bad "bin/rayavm.lib imports $n Raya_* names (want > 300, incl. Raya_NewInteger)"; fi
elif [[ -n "$nmtool" ]]; then
  for b in rayavm rayaaotruntime; do
    f="$sdk/bin/$b"; [[ -x "$f" ]] || { bad "no bin/$b"; continue; }
    if [[ $os == Darwin ]]; then syms=$("$nmtool" -gU "$f" 2>/dev/null | awk '{print $NF}' | sed 's/^_//')
    else syms=$("$nmtool" -D --defined-only "$f" 2>/dev/null | awk '{print $NF}'); fi
    n=$(echo "$syms" | grep -c '^Raya_' || true)
    if [[ $n -gt 300 ]] && echo "$syms" | grep -qx Raya_NewInteger; then ok "bin/$b exports $n Raya_* symbols"
    else bad "bin/$b exports $n Raya_* symbols (want > 300, incl. Raya_NewInteger)"; fi
  done
fi

# 3. Build the extension against include/ only.
w=$(mktemp -d)
srcs=("$here/raya_c_api_ext.c" "$here/raya_c_api_direct.c" "$inc/raya_api_dl.c")
case "$os" in
  Darwin) lib="$w/libraya_c_api_ext.dylib"
          cmd=("$cc" -std=c11 -Wall -Werror -Wno-unused-parameter -DRAYA_SHARED_LIB -I"$inc" -shared -fPIC
               -undefined dynamic_lookup -o "$lib" "${srcs[@]}") ;;
  windows) lib="$w/raya_c_api_ext.dll"
          cmd=("$cc" -std=c11 -Wall -Werror -Wno-unused-parameter -DRAYA_SHARED_LIB -I"$inc" -shared
               -o "$lib" "$here/raya_c_api_ext.c" "$inc/raya_api_dl.c") ;;
  *)      lib="$w/libraya_c_api_ext.so"
          cmd=("$cc" -std=c11 -Wall -Werror -Wno-unused-parameter -DRAYA_SHARED_LIB -I"$inc" -shared -fPIC
               -o "$lib" "${srcs[@]}") ;;
esac
if "${cmd[@]}" > "$w/cc.log" 2>&1; then ok "extension built with -I<sdk>/include only ($(basename "$cc"))"
else bad "extension build: $(tail -20 "$w/cc.log")"; echo "$fails failed"; exit 1; fi

# 4. Load it from Raya: JIT, then AOT.
cp "$here/raya_c_api_ext_test.ray" "$w/"
flags=(); [[ $os == windows ]] && flags=(--no-direct)
if (cd "$w" && "$raya" run raya_c_api_ext_test.ray "$lib" ${flags[@]+"${flags[@]}"}) > "$w/jit.log" 2>&1; then ok "raya run (JIT): $(tail -1 "$w/jit.log")"
else bad "raya run (JIT):"; cat "$w/jit.log"; fi
if (cd "$w" && "$raya" compile exe raya_c_api_ext_test.ray -o "ext_test$exe") > "$w/aotc.log" 2>&1 \
   && (cd "$w" && "./ext_test$exe" "$lib" ${flags[@]+"${flags[@]}"}) > "$w/aot.log" 2>&1; then
  ok "raya compile exe (AOT): $(tail -1 "$w/aot.log")"
else bad "raya compile exe (AOT):"; cat "$w/aotc.log" "$w/aot.log" 2>/dev/null; fi
rm -rf "${w:?}"
if [[ $fails -eq 0 ]]; then echo "raya c api extension: all passed"; else echo "raya c api extension: $fails failed"; fi
exit $((fails > 0))
