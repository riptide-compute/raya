#!/bin/sh
# Copyright (c) 2026, Riptide. Please see the AUTHORS file
# for details. All rights reserved. Use of this source code is governed by a
# BSD-style license that can be found in the LICENSE file.
#
# Compile checks for Raya's C API (runtime/include/raya_*.h, raya_api_dl.c,
# internal/raya_api_dl_impl.h: what the SDK's include/ ships). Needs only clang
# and python3, no SDK build:
#   runtime/tests/raya_c_api/check.sh
# The end-to-end test on a built SDK is extension/run.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
inc="$root/runtime/include"
cc=${CC:-clang}
flags="-fsyntax-only -Wall -Wextra -Werror -Wno-unused-parameter"
tmp=$(mktemp -d)

python3 "$root/tool/raya_gen_c_api.py" --check
echo "ok generated files are up to date"

# The shipped files, copied on their own: they must not need anything else.
mkdir -p "$tmp/include/internal"
for f in raya_api.h raya_native_api.h raya_tools_api.h raya_version.h raya_api_dl.h raya_api_dl.c; do
  cp "$inc/$f" "$tmp/include/$f"
done
cp "$inc/internal/raya_api_dl_impl.h" "$tmp/include/internal/"
if grep -n -i 'dart' -r "$tmp/include" | grep -v -E 'Copyright \(c\) [0-9]{4}, the Dart project authors|kDartSnapshot'; then
  echo "FAIL upstream names in the shipped files (above)"; exit 1
fi
echo "ok no upstream names in the shipped files (beyond the upstream copyright line and AOT snapshot symbol names)"

for h in raya_api.h raya_native_api.h raya_tools_api.h raya_version.h raya_api_dl.h; do
  printf '#include "%s"\n' "$h" | $cc -x c -std=c11 $flags -I"$tmp/include" -
  printf '#include "%s"\n' "$h" | $cc -x c++ -std=c++17 $flags -I"$tmp/include" -
  echo "ok $h standalone (C, C++)"
done

$cc -x c -std=c11 $flags -I"$tmp/include" "$here/raya_api_dl_test.c"
$cc -x c++ -std=c++17 $flags -I"$tmp/include" "$here/raya_api_dl_test.c"
for f in raya_c_api_ext.c raya_c_api_direct.c; do
  $cc -x c -std=c11 $flags -DRAYA_SHARED_LIB -I"$tmp/include" "$here/extension/$f"
done
echo "ok raya_api_dl_test.c (C, C++), extension/*.c"

$cc -x c -std=c11 -fsyntax-only -Wall -Werror -Wno-unused-parameter -I"$tmp/include" "$tmp/include/raya_api_dl.c"
$cc -x c -std=c11 -fsyntax-only -Wall -Werror -Wno-unused-parameter -DRAYA_SHARED_LIB -I"$tmp/include" "$tmp/include/raya_api_dl.c"
echo "ok raya_api_dl.c (C, with and without RAYA_SHARED_LIB)"

# The VM's internal headers and Raya's can share a translation unit (an embedder moving over file by file).
printf '#include "dart_api_dl.h"\n#include "dart_tools_api.h"\n#include "raya_api_dl.h"\n#include "raya_tools_api.h"\n' |
  $cc -x c++ -std=c++17 $flags -I"$inc" -
echo "ok raya_*.h and the internal dart_*.h together"

# Same ABI: every struct and enum type has the size of its internal counterpart (only the names differ).
python3 - "$inc" > "$tmp/abi.cc" <<'PY'
import re, sys
inc = sys.argv[1]
print('#include "dart_api_dl.h"\n#include "dart_tools_api.h"\n#include "raya_api_dl.h"\n#include "raya_tools_api.h"')
seen = set()
for h in ('raya_api.h', 'raya_native_api.h', 'raya_tools_api.h'):
    code = open('%s/%s' % (inc, h)).read()
    for name in re.findall(r'\}\s*(Raya_\w+)\s*;', code):
        if name not in seen:
            seen.add(name)
            print('static_assert(sizeof(%s) == sizeof(%s), "%s");' % (name, 'Dart_' + name[5:].replace('Raya', 'Dart'), name))
print('/* %d types */' % len(seen))
PY
$cc -x c++ -std=c++17 $flags -I"$inc" "$tmp/abi.cc"
echo "ok same sizes as the internal types ($(tail -1 "$tmp/abi.cc"))"

# Every function and macro --list reports resolves.
python3 "$root/tool/raya_gen_c_api.py" --list | awk -F'\t' '
  BEGIN { print "#include \"raya_api_dl.h\"\n#include \"raya_tools_api.h\"" }
  $2 == "macro" { print "#ifndef " $3 "\n#error " $3 "\n#endif"; n++ }
  END { print "/* " n " macros */" }' > "$tmp/names.c"
$cc -x c -std=c11 -fsyntax-only -I"$tmp/include" "$tmp/names.c"
echo "ok every macro is defined ($(tail -1 "$tmp/names.c"))"
rm -r "${tmp:?}"
