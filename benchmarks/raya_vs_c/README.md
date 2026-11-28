# Raya vs C and C++ benchmarks

The programs behind [docs/benchmarks.md](../../docs/benchmarks.md). Each benchmark has a C (`.c`), C++ (`.cc`) and
Raya (`.ray`) version of the same algorithm, prints a `CHECK` line so the outputs can be compared, and times only its
kernel.

```sh
RAYA=$(which raya) raya run build.ray     # builds every variant (clang -O3 for C/C++, raya compile exe for Raya)
raya run run.ray                          # 15 interleaved rounds, results/runs.jsonl
raya run analyze.ray                      # medians, 95% confidence intervals, ratios
raya run verify.ray                       # element-by-element matrix checks
```
