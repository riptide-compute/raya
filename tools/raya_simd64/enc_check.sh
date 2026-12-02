#!/usr/bin/env bash
# Raya (SP-040): checks raya_vec_x64_enc.h against objdump (x64 Linux, binutils).
#   tools/raya_simd64/enc_check.sh   (from the SDK root)
set -euo pipefail
t=$(mktemp -d)
c++ -std=c++17 -I runtime -o "$t/enc" tools/raya_simd64/enc_check.cc
"$t/enc" "$t/bytes.bin" > "$t/expected.txt"
objdump -D -b binary -m i386:x86-64 "$t/bytes.bin" | sed -n 's/^ *[0-9a-f]*:\t[0-9a-f ]*\t//p' \
  | sed 's/ \{2,\}/ /g; s/[[:space:]]*$//' > "$t/got.txt"
cut -f1 "$t/expected.txt" | sed 's/ \{2,\}/ /g' > "$t/want.txt"
bad=0
paste -d'|' "$t/want.txt" "$t/got.txt" | while IFS='|' read -r want got; do
  w=$(echo "$want" | tr -s ' '); g=$(echo "$got" | tr -s ' ')
  if [[ "$w" != "$g" ]]; then echo "DIFF want: $w"; echo "      got:  $g"; fi
done
n=$(wc -l < "$t/want.txt"); m=$(wc -l < "$t/got.txt")
echo "forms $n, disassembled $m"
rm -rf "${t:?}"
