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

They build and run on macOS, Linux and Windows (x64 and arm64). `CC` / `CXX` pick the compilers (default `clang` /
`clang++` on PATH); C and C++ get `-O3` plus `-mcpu=native` on arm64 or `-march=native` on x64. Raya's matrix kernels
(`raya_matmul_*`) are Apple arm64 only and Accelerate is macOS only, so elsewhere the matrix benchmarks compare the
loop versions, and verify.ray checks Raya loops against C loops.
