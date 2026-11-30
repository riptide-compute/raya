# Developer notes for working on Kernel

## Testing changes to pkg/kernel

Analyze the package with the Raya analyzer:

```bash
(cd pkg/kernel && raya analyze bin lib test)
```

Run the unit tests of the packages a Kernel change most directly affects:

```bash
python3 tools/test.py -m release pkg/kernel
python3 tools/test.py -m release pkg/front_end
python3 tools/test.py -m release pkg/compiler
```

Run the end-to-end language tests in the JIT configuration (the default for `-r vm`):

```bash
python3 tools/test.py -m release -r vm language
```

Optionally (this is slow), run them in the AOT configuration too. Build the precompiled runtime first; see
[Testing](Testing.md#configurations) for the AOT `-c`/`-r` values:

```bash
tools/sdks/*-sdk/bin/raya tools/build.ray -m release runtime_precompiled
python3 tools/test.py -m release -c <AOT> -r <AOT-runtime> language co19
```

For changes that can affect the web compilers, compare what Raya to JS produces for the same program before
and after the change.
