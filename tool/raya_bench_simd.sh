#!/usr/bin/env bash
# Raya (SP-008): SIMD kernels vs C. Usage:
#   tool/raya_bench_simd.sh [--out file.tsv] name=/path/to/dart-sdk ...
# Builds benchmarks/RayaSimd/c/raya_simd.c with clang -O2 ("c": auto-vectorised,
# plus hand-written NEON kernels) and -O2 -fno-vectorize -fno-slp-vectorize
# ("c-novec"), compiles benchmarks/RayaSimd/dart/RayaSimd.dart AOT with each SDK and
# writes "<runner>\t<kernel>/<variant>\t<ns per element>\t<checksum>" rows.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out=""; sdks=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --out) out="$2"; shift 2 ;;
    *) sdks+=("$1"); shift ;;
  esac
done
[[ ${#sdks[@]} -gt 0 ]] || { echo "usage: $0 [--out f.tsv] name=/path/to/dart-sdk ..." >&2; exit 2; }
build="$(mktemp -d)"; trap 'rm -rf "$build"' EXIT
clang -O2 -o "$build/c" "$root/benchmarks/RayaSimd/c/raya_simd.c" -lm
clang -O2 -fno-vectorize -fno-slp-vectorize -o "$build/c-novec" "$root/benchmarks/RayaSimd/c/raya_simd.c" -lm
runners=(c c-novec)
for s in "${sdks[@]}"; do
  "${s#*=}/bin/dart" compile exe -o "$build/${s%%=*}" "$root/benchmarks/RayaSimd/dart/RayaSimd.dart" > /dev/null
  runners+=("${s%%=*}")
done
{
  echo "# $(date '+%Y-%m-%d %H:%M') $(sysctl -n machdep.cpu.brand_string 2>/dev/null); load $(sysctl -n vm.loadavg 2>/dev/null)"
  for r in "${runners[@]}"; do "$build/$r" | sed "s/^/$r	/"; done
} | tee ${out:+"$out"}
