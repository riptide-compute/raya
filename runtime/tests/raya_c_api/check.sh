#!/bin/sh
# Copyright (c) 2026, Riptide. Please see the AUTHORS file
# for details. All rights reserved. Use of this source code is governed by a
# BSD-style license that can be found in the LICENSE file.
#
# Compile checks for the Raya C API headers (runtime/include/raya_*.h). Needs
# only clang and python3, no SDK build:
#   runtime/tests/raya_c_api/check.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
inc="$root/runtime/include"
cc=${CC:-clang}
flags="-fsyntax-only -Wall -Wextra -Werror -Wno-unused-parameter -I$inc"

python3 "$root/tool/raya_gen_c_api_aliases.py" --check
echo "ok generated headers are up to date"

for h in raya_api.h raya_native_api.h raya_tools_api.h raya_version.h raya_api_dl.h; do
  printf '#include "%s"\n' "$h" | $cc -x c -std=c11 $flags -
  printf '#include "%s"\n' "$h" | $cc -x c++ -std=c++17 $flags -
  echo "ok $h standalone (C, C++)"
done

$cc -x c -std=c11 $flags "$here/raya_api_dl_test.c"
$cc -x c++ -std=c++17 $flags "$here/raya_api_dl_test.c"
echo "ok raya_api_dl_test.c (C, C++)"

# raya_api_dl.c is C, like the file it wraps.
$cc -x c -std=c11 -fsyntax-only -I"$inc" "$inc/raya_api_dl.c"
$cc -x c -std=c11 -fsyntax-only -DRAYA_SHARED_LIB -I"$inc" "$inc/raya_api_dl.c"
echo "ok raya_api_dl.c (C, with and without RAYA_SHARED_LIB)"

# Every mapped name resolves: functions, _DL pointers, types, enumerators, macros.
tmp=$(mktemp -d)
python3 "$root/tool/raya_gen_c_api_aliases.py" --list | awk -F'\t' '
  BEGIN { print "#include \"raya_api_dl.h\"\n#include \"raya_tools_api.h\"\nvoid names(void) {" }
  $2 == "function" || $2 == "variable" { print "  (void)&" $3 ";" }
  $2 == "enumerator" { print "  (void)" $3 ";" }
  $2 == "type" { print "  { " $3 "* p = 0; (void)p; }" }
  $2 == "macro" { macros = macros "#ifndef " $3 "\n#error " $3 "\n#endif\n" }
  END { print "}"; printf "%s", macros; print "/* " NR " names */" }' > "$tmp/names.c"
$cc -x c -std=c11 -fsyntax-only -Wno-deprecated-declarations -I"$inc" "$tmp/names.c"
$cc -x c++ -std=c++17 -fsyntax-only -Wno-deprecated-declarations -I"$inc" "$tmp/names.c"
echo "ok every mapped name resolves ($(tail -1 "$tmp/names.c"))"
rm -r "${tmp:?}"
