#!/usr/bin/env bash
# Splart (memory lane): time and scavenges per kernel of benchmarks/ScMemory.
#
# Usage: tool/splart_bench_memory.sh [out-dir] [kernel|all] [-- extra gen_snapshot flags]
#   out-dir defaults to xcodebuild/ReleaseARM64. Compiles the benchmark AOT
#   (gen_kernel --aot, then the non-product gen_snapshot as a Mach-O dylib:
#   macOS 27 kills dartaotruntime loading an ELF snapshot), then runs each
#   kernel in its own non-product dartaotruntime process with --verbose-gc and
#   prints "<kernel>\t<ns/op>\t<scavenges>\t<checksum>". Scavenges cover the
#   warm-up and every timed run (6 runs of the kernel).
#   SPLART_BENCH_SDK=<checkout>/sdk compiles and runs with another checkout's
#   gen_kernel and build (e.g. splart/main, for the before numbers).
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"; cd "$root"
src="$root/benchmarks/ScMemory/dart/ScMemory.dart"
cd "${SPLART_BENCH_SDK:-$root}"
out="${1:-xcodebuild/ReleaseARM64}"; shift || true
only="${1:-all}"; shift || true
[[ "${1:-}" == "--" ]] && shift
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
"$out/dart" pkg/vm/bin/gen_kernel.dart --platform "$out/vm_platform.dill" --aot \
  --packages="$PWD/.dart_tool/package_config.json" -o "$tmp/bench.dill" "$src" > "$tmp/compile.log" 2>&1 \
  || { cat "$tmp/compile.log"; exit 1; }
"$out/gen_snapshot" --snapshot-kind=app-aot-macho-dylib --macho="$tmp/bench.so" "$@" "$tmp/bench.dill" \
  >> "$tmp/compile.log" 2>&1 || { cat "$tmp/compile.log"; exit 1; }
kernels="$(grep -o "^  '[a-z_]*': (" "$src" | sed "s/^  '\([a-z_]*\)'.*/\1/")"
for k in $kernels; do
  [[ "$only" == all || "$only" == "$k" ]] || continue
  "$out/dartaotruntime" --verbose-gc "$tmp/bench.so" "$k" > "$tmp/run.out" 2> "$tmp/run.err"
  scav="$(grep -c 'Scavenge' "$tmp/run.err" || true)"
  awk -F'\t' -v s="$scav" '{print $1 "\t" $2 "\t" s "\t" $3}' "$tmp/run.out"
done
