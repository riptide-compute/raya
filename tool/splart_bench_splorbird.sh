#!/usr/bin/env bash
# SP-009 benchmark: the monorepo's dart_vs_c kernels (benchmarks/Splorbird) as plain AOT, AOT with
# --splorbird-patchable-calls, and with every kernel replaced by bytecode from a patch (interpreted).
# Interleaved, best of N (default 3). Writes a TSV to stdout.
# Usage: tool/splart_bench_splorbird.sh <out dir built with dart_dynamic_modules=true> [N]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(cd "${1:?usage: $0 <out dir> [N]}" && pwd)"; N="${2:-3}"
w="$(mktemp -d)"; trap 'rm -rf "$w"' EXIT
cp "$root"/benchmarks/Splorbird/* "$w/"; cd "$w"; mkdir -p .dart_tool runs
cat > .dart_tool/package_config.json <<JSON
{"configVersion":2,"packages":[{"name":"dynamic_modules","rootUri":"file://$root/pkg/dynamic_modules","packageUri":"lib/","languageVersion":"3.5"}]}
JSON
gk=("$OUT/dartaotruntime_product" "$OUT/gen/gen_kernel_aot.dart.snapshot" --target vm --packages .dart_tool/package_config.json
    -Ddart.vm.product=true --no-embed-sources --platform "$OUT/vm_platform.dill" --dynamic-interface dynamic_interface.yaml)
"${gk[@]}" --aot -o aot.dill app.dart
"${gk[@]}" --no-aot -o jit.dill app.dart
"$OUT/gen_snapshot_product" --snapshot-kind=app-aot-macho-dylib --macho=plain.dylib aot.dill
"$OUT/gen_snapshot_product" --snapshot-kind=app-aot-macho-dylib --macho=patchable.dylib --splorbird-patchable-calls aot.dill
codesign -f -s - plain.dylib patchable.dylib 2>/dev/null
"$OUT/dartaotruntime_product" "$OUT/gen/dart2bytecode.dart.snapshot" --platform "$OUT/vm_platform.dill" --target vm \
  --packages .dart_tool/package_config.json -Ddart.vm.product=true --import-dill jit.dill \
  --validate dynamic_interface.yaml -o patch.bytecode patch.dart
R="$OUT/dartaotruntime_product"
for i in $(seq 1 "$N"); do
  "$R" plain.dylib all runs=5 > "runs/plain.$i.tsv"
  "$R" patchable.dylib all runs=5 > "runs/patchable.$i.tsv"
  "$R" patchable.dylib all patch=patch.bytecode runs=2 > "runs/replaced.$i.tsv"
done
echo "# $(date '+%F %R') $(sysctl -n machdep.cpu.brand_string) $(sw_vers -productVersion); load {$(sysctl -n vm.loadavg)}"
echo "# patch: $(wc -c < patch.bytecode | tr -d ' ') bytes, $(grep -o 'replaced in [0-9]* us' runs/replaced.1.tsv | head -1)"
python3 -I - <<'PY'
import glob
def best(kind):
    d, ck = {}, {}
    for p in sorted(glob.glob(f'runs/{kind}.*.tsv')):
        for l in open(p):
            if l.startswith('#') or '\t' not in l: continue
            n, ns, c = l.rstrip('\n').split('\t'); ns = float(ns)
            if n not in d or ns < d[n]: d[n] = ns
    return d
pl, pa, re = best('plain'), best('patchable'), best('replaced')
print('kernel\taot_ns\taot_patchable_ns\tpatchable_cost\tinterpreted_ns\tslowdown')
for n in pl:
    print(f'{n}\t{pl[n]:.3f}\t{pa[n]:.3f}\t{pa[n]/pl[n]:.2f}\t{re[n]:.1f}\t{re[n]/pl[n]:.0f}')
PY
