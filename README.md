<p align="center">
  <img src="docs/assets/raya/raya-wordmark.svg" alt="Raya" width="280">
</p>

<h3 align="center">One language, from the GPU kernel to the app.</h3>

<p align="center">
  <a href="https://riptidecompute.com/raya">riptidecompute.com/raya</a> ·
  <a href="docs/raya/README.md">Documentation</a> ·
  <a href="#install">Install</a> ·
  <a href="#raya-vs-c-and-c">Raya vs C and C++</a> ·
  <a href="docs/benchmarks.md">Every benchmark</a> ·
  <a href="RAYA_PATCHES.md">Every change, with its test</a> ·
  <a href="https://riptidecompute.com/support"><b>Support Raya</b></a>
</p>

---

**Raya** is a programming language, compiler and runtime from [Riptide](https://riptidecompute.com). It
starts from Dart and keeps what makes Dart good: sound null safety, a fast VM with hot reload for
development, and ahead-of-time compilation to native code. Then it goes further for the code we write every
day: **exact maths, values that live in registers, native SIMD, and the CPU's matrix unit**, in the language.

```raya
// main.ray
data class Point(final int x, final int y);

void main() {
  final a = Point(3, 4);
  print(a);                   // Point(x: 3, y: 4)
  print(a == Point(3, 4));    // true
  print(a.copyWith(y: 5));    // Point(x: 3, y: 5)
}
```

```sh
raya run --enable-experiment=raya-data-classes main.ray
```

Source files are `.ray`. The core libraries are `raya:` (`raya:core`, `raya:typed_data`, `raya:io`,
`raya:concurrent` …). The tool is `raya`.

## Documentation

**[docs/raya](docs/raya/README.md)**: getting started, coming from Dart, the language (value classes, data
classes, shared data), performance (SIMD, the matrix unit, allocation-free loops), exact maths, the `raya`
tool, packages, experiments and an FAQ. Every runnable sample in the docs is run by
`tool/raya_docs_check.sh`, so the docs can't drift from the language.

## Install

Raya is open source as of November 2026, and the first downloadable release is being built now.

| | |
|---|---|
| **macOS (Homebrew)** | `brew install riptide-compute/tap/raya` (with the first release) |
| **macOS and Linux** | `curl -fsSL https://riptidecompute.com/raya/install.sh \| sh` (with the first release) |
| **mise** | `mise use -g github:riptide-compute/raya` (with the first release) |
| **Windows** | after the first Linux and macOS releases |
| **From source** | see [Build from source](#build-from-source) |

Watch the repository or check [Releases](https://github.com/riptide-compute/raya/releases) to know when the first
build lands (macOS on Apple silicon first, then Linux x64 and arm64).

Libraries come through Raya's package manager:

```sh
raya create my_app      # a new project
cd my_app
raya pub add <package>  # add a dependency to pubspec.yaml
raya run
raya compile exe bin/my_app.ray   # one native executable
```

## Raya vs C and C++

Apple M5 Pro, macOS 27.2.1, Apple clang 21.0.0 `-O3` (C++ `-std=c++20`). 15 runs of every variant in
shuffled order, each started with the machine's load under 4.5; medians with 95% confidence intervals.
Every result was checked: each language printed the same answer. Ratio = their time ÷ Raya's time
(above 1 means Raya is faster).

### Matrix maths: built into the runtime, on the CPU's matrix unit

| | Raya | C | C++ | Raya is |
|---|---|---|---|---|
| exact int8 → int32 multiply, 1024³ | **0.63 ms** | 42.9 ms (clang-vectorized loops) | 42.0 ms | **68× faster** than C |
| exact int8 → int32 multiply, 2048³ | **3.99 ms** | 337 ms | 336 ms | **84× faster** than C |
| float64 multiply, 1024³, one core | **5.42 ms** | 13.6 ms with Apple's Accelerate | 121 ms (loops) | **2.5× faster** than Accelerate |
| float32 multiply, 1024³ | **1.18 ms** | 1.62 ms with Apple's Accelerate | – | **1.38× faster** than Accelerate |

All 1,048,576 int8 results match C exactly. Apple's Accelerate has no int8 matrix multiply, so plain loops
are what C gets out of the box; Raya calls its runtime's matrix kernels from ordinary Raya code.

### Exact geometry: 8 million pairs of 3D vectors, which are within 45° of each other?

| | time | answer |
|---|---|---|
| **Raya, exact whole-number geometry** | **36.0 ms** | **1,179,183: every pair right** |
| C, `sqrt` + `acos` | 59.9 ms | 1,179,023: misses 160 pairs at exactly 45° |
| C++, `std::sqrt` + `std::acos` | 60.4 ms | 1,179,023: misses 160 pairs |

Raya's exact form is **1.66× faster than C's usual form, and right**. (C written with the same integer
test is exact too; [docs/benchmarks.md](docs/benchmarks.md) has every row.)

### The classic benchmarks

| | Raya | C | C++ | vs C | vs C++ |
|---|---|---|---|---|---|
| binary-trees, depth 18 | **403 ms** | 620 ms | 794 ms (`std::unique_ptr`) | **1.54×** | **1.97×** |
| spectral-norm, n = 3000 | **221 ms** | 276 ms | 276 ms | **1.25×** | **1.25×** |
| fannkuch-redux, n = 10 | **150 ms** | 159 ms | 132 ms | **1.06×** | |
| hash map, 2M keys / 8M operations | **304 ms** | 117 ms | 402 ms (`std::unordered_map`) | | **1.32×** |

The full table, including the benchmarks where C is still ahead today (start-up time, string building,
n-body, mandelbrot, JSON), is in **[docs/benchmarks.md](docs/benchmarks.md)**, with how each was measured.

## What Raya adds to Dart

Every change is listed in [RAYA_PATCHES.md](RAYA_PATCHES.md) with the test that guards it. A change without
a guarding test isn't accepted, and `main` only moves when every test passes.

**In `main` today**

- **Value classes** (`@pragma('raya:value')`): no identity, so vectors, rotors and fractions live in
  registers instead of on the heap.
- **Data classes**: `==`, `hashCode`, `toString` and `copyWith` from the primary constructor, with no code
  generator (`--enable-experiment=raya-data-classes`).
- **Allocation-free hot loops**: escape analysis turns records and value classes into registers.
- **Native SIMD on arm64**: `Float32x4`, `Int32x4` and `Float64x2` operations become single NEON
  instructions, with int8 dot products, multiply-accumulate and byte table lookups.
- **The CPU's matrix unit**: float32, exact int8 → int32 and int16 → int64 matrix multiply in the runtime.
- **Shared data between isolates** (`raya:concurrent`) on stable builds.
- **Parallel AOT compilation**: `raya compile` uses every core.

**Landing next**

- Value-class fields stored inline in other objects, one unboxed slot per field.
- Bounds checks hoisted out of loops: one proven guard per loop nest.
- `const` functions that run at compile time.
- JSON for data classes, with no `build_runner`.
- Zero failing and zero skipped tests on macOS arm64, JIT and AOT.

## Written in Raya

- **[Riptorch](https://riptidecompute.com)**: a machine-learning framework that runs PyTorch code; its
  engine (tensors, autograd) is Raya. `import riptorch as torch`.
- **An ACPI interpreter**, written from the public ACPI 6.5 specification in 4,629 lines of Raya, where the
  C library it replaces (uACPI) is 35,413.
- **A real-time 3D renderer** on Metal and Vulkan: physically based materials, image-based lighting, soft
  shadows, glTF 2.0, character animation with IK, levels of detail and digital humans.
- **Physics**: rigid bodies, cloth and soft bodies, fluids, finite elements and heat, orbital mechanics, and
  typed SI units.

## Build from source

Raya's own tools are written in Raya, so building Raya needs a Raya SDK first (the bootstrap).

```sh
git clone https://github.com/riptide-compute/raya.git && cd raya
tool/raya_bootstrap.sh --download            # a released Raya SDK into tools/sdks/dart-sdk
./tools/build.py --mode release --arch arm64 create_sdk runtime
xcodebuild/ReleaseARM64/dart-sdk/bin/raya --version
tool/raya_gate.sh                             # every guarding test
```

The third-party packages are in the repository, so there is no dependency sync step. See
[docs/Building.md](docs/Building.md) for each platform's toolchain.

## Support Raya

Raya is free and open source. If it helps you, help keep it moving:

- **Tip:** [$3](https://pay.splitclub.com/b/6oU00jeIf2UV6Sq4sw5EY05) · [$5](https://pay.splitclub.com/b/9B65kD9nV2UV1y6aQU5EY06) · [$10](https://pay.splitclub.com/b/aFa6oH8jRfHH6Sq6AE5EY07) · [$25](https://pay.splitclub.com/b/aFaaEXgQncvvekS4sw5EY08) · [any amount](https://pay.splitclub.com/b/fZu00j43B0MNgt03os5EY09)
- **Support monthly:** [$5/mo](https://pay.splitclub.com/b/4gMeVd2ZxfHH6Sq8IM5EY0a) · [$10/mo](https://pay.splitclub.com/b/bJe7sL9nV8ffa4Cf7a5EY0b) · [$25/mo](https://pay.splitclub.com/b/8x2dR97fNcvv2CacZ25EY0c)
- **Sponsor as a company:** Founding Partner, Gold, Silver or Bronze. Your logo goes here and on
  [riptidecompute.com/raya](https://riptidecompute.com/raya). See [the tiers](https://riptidecompute.com/support#sponsors).

### Sponsors

These spots are open. Claim one and your company's logo goes here and on [riptidecompute.com/raya](https://riptidecompute.com/raya).

**Founding Partners**

<p><a href="https://pay.splitclub.com/b/eVqeVd8jRfHH5Om6AE5EY0d"><img src="https://riptidecompute.com/assets/img/sponsor-founding.svg" width="270" alt="Your logo here: founding spot available"></a> <a href="https://pay.splitclub.com/b/eVqeVd8jRfHH5Om6AE5EY0d"><img src="https://riptidecompute.com/assets/img/sponsor-founding.svg" width="270" alt="Your logo here: founding spot available"></a> <a href="https://pay.splitclub.com/b/eVqeVd8jRfHH5Om6AE5EY0d"><img src="https://riptidecompute.com/assets/img/sponsor-founding.svg" width="270" alt="Your logo here: founding spot available"></a> </p>

**Gold**

<p><a href="https://pay.splitclub.com/b/fZu8wPfMjbrrccK8IM5EY0e"><img src="https://riptidecompute.com/assets/img/sponsor-gold.svg" width="200" alt="Your logo here: gold spot available"></a> <a href="https://pay.splitclub.com/b/fZu8wPfMjbrrccK8IM5EY0e"><img src="https://riptidecompute.com/assets/img/sponsor-gold.svg" width="200" alt="Your logo here: gold spot available"></a> <a href="https://pay.splitclub.com/b/fZu8wPfMjbrrccK8IM5EY0e"><img src="https://riptidecompute.com/assets/img/sponsor-gold.svg" width="200" alt="Your logo here: gold spot available"></a> <a href="https://pay.splitclub.com/b/fZu8wPfMjbrrccK8IM5EY0e"><img src="https://riptidecompute.com/assets/img/sponsor-gold.svg" width="200" alt="Your logo here: gold spot available"></a> </p>

**Silver**

<p><a href="https://pay.splitclub.com/b/eVq4gz0RpeDDdgOcZ25EY0f"><img src="https://riptidecompute.com/assets/img/sponsor-silver.svg" width="160" alt="Your logo here: silver spot available"></a> <a href="https://pay.splitclub.com/b/eVq4gz0RpeDDdgOcZ25EY0f"><img src="https://riptidecompute.com/assets/img/sponsor-silver.svg" width="160" alt="Your logo here: silver spot available"></a> <a href="https://pay.splitclub.com/b/eVq4gz0RpeDDdgOcZ25EY0f"><img src="https://riptidecompute.com/assets/img/sponsor-silver.svg" width="160" alt="Your logo here: silver spot available"></a> <a href="https://pay.splitclub.com/b/eVq4gz0RpeDDdgOcZ25EY0f"><img src="https://riptidecompute.com/assets/img/sponsor-silver.svg" width="160" alt="Your logo here: silver spot available"></a> <a href="https://pay.splitclub.com/b/eVq4gz0RpeDDdgOcZ25EY0f"><img src="https://riptidecompute.com/assets/img/sponsor-silver.svg" width="160" alt="Your logo here: silver spot available"></a> </p>

**Bronze**

<p><a href="https://pay.splitclub.com/b/7sY28rdEbdzzb8G9MQ5EY0g"><img src="https://riptidecompute.com/assets/img/sponsor-bronze.svg" width="130" alt="Your logo here: bronze spot available"></a> <a href="https://pay.splitclub.com/b/7sY28rdEbdzzb8G9MQ5EY0g"><img src="https://riptidecompute.com/assets/img/sponsor-bronze.svg" width="130" alt="Your logo here: bronze spot available"></a> <a href="https://pay.splitclub.com/b/7sY28rdEbdzzb8G9MQ5EY0g"><img src="https://riptidecompute.com/assets/img/sponsor-bronze.svg" width="130" alt="Your logo here: bronze spot available"></a> <a href="https://pay.splitclub.com/b/7sY28rdEbdzzb8G9MQ5EY0g"><img src="https://riptidecompute.com/assets/img/sponsor-bronze.svg" width="130" alt="Your logo here: bronze spot available"></a> <a href="https://pay.splitclub.com/b/7sY28rdEbdzzb8G9MQ5EY0g"><img src="https://riptidecompute.com/assets/img/sponsor-bronze.svg" width="130" alt="Your logo here: bronze spot available"></a> <a href="https://pay.splitclub.com/b/7sY28rdEbdzzb8G9MQ5EY0g"><img src="https://riptidecompute.com/assets/img/sponsor-bronze.svg" width="130" alt="Your logo here: bronze spot available"></a> </p>

## Contributing

Issues and pull requests are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md). Security reports go to the
address in [SECURITY.md](SECURITY.md).

## Licence

Raya is built on the [Dart SDK](https://github.com/dart-lang/sdk) and keeps its BSD 3-clause licence and
patent grant ([LICENSE](LICENSE), [PATENT_GRANT](PATENT_GRANT)). Raya is not affiliated with or endorsed
by Google. Dart's own README is kept as [README.dart-sdk](README.dart-sdk).
