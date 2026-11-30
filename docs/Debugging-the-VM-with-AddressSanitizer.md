# Debugging the VM with AddressSanitizer

## Building and testing

`tools/build.ray` takes `--sanitizer asan|lsan|msan|tsan|ubsan`. A sanitizer build goes to its own output
directory, for example `out/ReleaseASANX64` (`xcodebuild/ReleaseASANARM64` on an Apple silicon Mac). Run the
tests against it by passing the same `--sanitizer` to `tools/test.py`.

In the commands below, `raya` is the bootstrap SDK's `raya` (`tools/sdks/*-sdk/bin/raya`), and the
symbolizer path is for an x64 Linux host; use the `llvm-symbolizer` of your host's clang under `buildtools/`.

### AddressSanitizer

```bash
export ASAN_OPTIONS="handle_segv=0:detect_leaks=1:detect_stack_use_after_return=0:disable_coredump=0:abort_on_error=1"
export ASAN_SYMBOLIZER_PATH="$PWD/buildtools/linux-x64/clang/bin/llvm-symbolizer"
raya tools/build.ray --mode release --arch x64 --sanitizer asan runtime runtime_precompiled create_sdk
python3 tools/test.py --mode release --arch x64 --sanitizer asan -r vm vm
```

### MemorySanitizer

```bash
export MSAN_OPTIONS="handle_segv=0:detect_leaks=1:detect_stack_use_after_return=0:disable_coredump=0:abort_on_error=1"
export MSAN_SYMBOLIZER_PATH="$PWD/buildtools/linux-x64/clang/bin/llvm-symbolizer"
raya tools/build.ray --mode release --arch x64 --sanitizer msan runtime runtime_precompiled create_sdk
python3 tools/test.py --mode release --arch x64 --sanitizer msan -r vm vm
```

### LeakSanitizer

```bash
export ASAN_OPTIONS="handle_segv=0:detect_leaks=1:detect_stack_use_after_return=0:disable_coredump=0:abort_on_error=1"
export ASAN_SYMBOLIZER_PATH="$PWD/buildtools/linux-x64/clang/bin/llvm-symbolizer"
raya tools/build.ray --mode release --arch x64 --sanitizer lsan runtime runtime_precompiled create_sdk
python3 tools/test.py --mode release --arch x64 --sanitizer lsan -r vm vm
```

### ThreadSanitizer

```bash
export TSAN_OPTIONS="handle_segv=0:disable_coredump=0:abort_on_error=1"
export TSAN_SYMBOLIZER_PATH="$PWD/buildtools/linux-x64/clang/bin/llvm-symbolizer"
raya tools/build.ray --mode release --arch x64 --sanitizer tsan runtime runtime_precompiled create_sdk
python3 tools/test.py --mode release --arch x64 --sanitizer tsan -r vm vm
```

### UndefinedBehaviorSanitizer

```bash
export UBSAN_OPTIONS="handle_segv=0:disable_coredump=0:abort_on_error=1"
export UBSAN_SYMBOLIZER_PATH="$PWD/buildtools/linux-x64/clang/bin/llvm-symbolizer"
raya tools/build.ray --mode release --arch x64 --sanitizer ubsan runtime runtime_precompiled create_sdk
python3 tools/test.py --mode release --arch x64 --sanitizer ubsan -r vm vm
```

`handle_segv=0` matters when running the test suite: several tests are expected to segfault, and they fail if
the sanitizer installs its own segfault handler.

Tests marked `Requirements=asan` or `Requirements=tsan` (see [test requirements](Test-Requirements.md)) only
run in the matching sanitizer build. On macOS arm64, `tool/raya_gate.sh` builds ASan and TSan variants of the
release build and runs the VM's sanitizer tests (the `asan` and `tsan` folders under `runtime/tests/vm/`) in
both JIT and AOT. Its sanitizer builds leave out the codesigning identity: an ad-hoc signature with the
hardened runtime makes dyld refuse clang's sanitizer runtime library.

## Development

AddressSanitizer works at the C++ level, so it doesn't know about code that the VM's JIT compiler generates,
or about direct manipulation of the stack from C++.

Use the macro `ASAN_UNPOISON(ptr, len)` (`runtime/platform/address_sanitizer.h`) to tell ASan about a region
of the stack that was changed outside portable C++ code.

### Stack pointer

With `detect_stack_use_after_return=1`, ASan returns a fake stack pointer when you take the address of a local
variable. Use `OSThread::GetCurrentStackPointer()` to get the real stack pointer (it calls a tiny pregenerated
stub).
