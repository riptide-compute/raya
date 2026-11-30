# Testing the VM

In these commands, `raya` is the bootstrap SDK's `raya` (`tools/sdks/*-sdk/bin/raya`). See
[Testing](Testing.md#configurations) for the AOT `-c`/`-r` values written here as `<AOT>` and `<AOT-runtime>`.

## JIT

```bash
raya tools/build.ray -m all runtime
python3 tools/test.py -m all -r vm
```

## AddressSanitizer

```bash
raya tools/build.ray -m release --sanitizer asan runtime
python3 tools/test.py -m release --sanitizer asan -r vm -t240
```

## ThreadSanitizer

```bash
raya tools/build.ray -m release --sanitizer tsan runtime
python3 tools/test.py -m release --sanitizer tsan -r vm
```

More on sanitizer builds in [Debugging the VM with AddressSanitizer](Debugging-the-VM-with-AddressSanitizer.md).

## Precompilation (AOT)

```bash
raya tools/build.ray -m release runtime_precompiled
python3 tools/test.py -m release -c <AOT> -r <AOT-runtime>
```

## Precompilation on Android devices

```bash
raya tools/build.ray -m release -a arm64 --os=android runtime_precompiled
export PATH=$PATH:$PWD/third_party/android_tools/sdk/platform-tools
python3 tools/test.py -m release -a arm64 --system=android -c <AOT> -r <AOT-runtime>
```

See [Building the VM for Android](Building-the-VM-for-Android.md) for the Android setup.

## App snapshots

```bash
raya tools/build.ray -m all runtime
python3 tools/test.py -m all -c app_jitk
```

## The VM's own tests

The VM's tests live in `runtime/tests/vm/` (the `vm` suite); Raya's additions are the `raya_*` tests there.
The C++ unit tests are built as the `run_vm_tests` target.
