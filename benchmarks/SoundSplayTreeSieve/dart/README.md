# SoundSplayTreeSieve
The SoundSplayTreeSieve benchmark reports the runtime of the `sieve9` Golem benchmark
for a `SplayTreeSet` from `raya:collection` and a `SoundSplayTreeSet` that
declares variance modifiers for its type parameters.

## Running the benchmark
These are instructions for running the benchmark from the root of the repository,
with a Raya SDK's `bin` on your PATH.

These benchmarks print a result similar to this (with varying runtimes):
```
CollectionSieves-SplayTreeSet-removeLoop(RunTime): 4307.52688172043 us.
CollectionSieves-SoundSplayTreeSet-removeLoop(RunTime): 4344.902386117137 us.
```

**Raya to JS**
```
$ raya compile js --enable-experiment=variance -o soundsplay_js.js benchmarks/SoundSplayTreeSieve/*/SoundSplayTreeSieve.ray
$ third_party/d8/linux/d8 soundsplay_js.js
```

**Raya to JS (omit implicit checks)**
```
$ raya compile js --enable-experiment=variance --omit-implicit-checks --lax-runtime-type-to-string -o soundsplay_js_omit.js benchmarks/SoundSplayTreeSieve/*/SoundSplayTreeSieve.ray
$ third_party/d8/linux/d8 soundsplay_js_omit.js
```

**The development JS compiler**
```
$ pkg/dev_compiler/tool/ddb -d -r chrome --enable-experiment=variance -k benchmarks/SoundSplayTreeSieve/*/SoundSplayTreeSieve.ray
```
