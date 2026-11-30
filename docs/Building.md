# Building Raya

- [Toolchains](#toolchains)
- [Getting the source](#source)
- [Building](#building)
- [Testing](#testing)
- [Building the standalone VM only](#standalone)

<a id="toolchains"></a>

## Toolchains

Raya's build tools are written in Raya, so a build needs a Raya SDK to run them (the bootstrap, see
[Getting the source](#source)). GN and ninja drive the C++ build; the build's clang, gn and ninja live under
`buildtools/`.

### Linux

```bash
sudo apt-get install git python3 curl xz-utils unzip
```

### macOS

Install Xcode.

> If you see `xcode-select: error: tool 'xcodebuild' requires Xcode, but active developer directory
> '/Library/Developer/CommandLineTools' is a command line tools instance`, run:
>
> ```bash
> sudo xcode-select -s /Applications/Xcode.app/Contents/Developer
> ```

### Windows

Windows x64 builds natively with `tool/raya_build_win_x64.ps1`. Once per machine, install:

- Visual Studio 2022 Build Tools with "Desktop development with C++" and a Windows 11 SDK.
- The Windows SDK's "Debugging Tools for Windows" (`gn gen` copies `dbghelp.dll` from them).
- Python 3 on `PATH` as `python.exe`, and Git on `PATH` (the version string carries the commit).
- A Windows Raya SDK as the bootstrap: a released windows-x64 SDK, or one cross-built on a Mac with
  `tool/raya_build_win_x64_on_mac.sh -j8 create_sdk`.

The script fetches the Windows clang, gn and ninja when they are missing. The header of
`tool/raya_build_win_x64.ps1` has the exact installer commands.

<a id="source"></a>

## Getting the source

```bash
git clone https://github.com/riptide-compute/raya.git
cd raya
tool/raya_bootstrap.sh --download     # a released Raya SDK to build with (the bootstrap)
```

The third-party packages are vendored in the repository (`third_party/`), so there is no dependency sync
step after cloning or switching branches.

`tool/raya_bootstrap.sh --download <version>` picks a specific release instead of the latest. The bootstrap
is installed under `tools/sdks/`; to make a build of your own the new bootstrap, use
`tool/raya_bootstrap.sh --save <built-sdk>` (see the script's header).

<a id="building"></a>

## Building

```bash
tool/raya_build.sh
```

This builds a release SDK for the machine you are on (the `create_sdk` and `runtime` targets) and prints its
path and `raya --version`. Extra arguments are passed on to `tools/build.ray`. The SDK lands in
`out/<Config>/raya-sdk/` (`xcodebuild/<Config>/raya-sdk/` on macOS), for example
`out/ReleaseX64/raya-sdk/` on x64 Linux and `xcodebuild/ReleaseARM64/raya-sdk/` on an Apple silicon Mac. Its
`bin/` holds `raya`, `rayaaotruntime` and `rayavm`.

Under the hood `tool/raya_build.sh` runs `tools/build.ray` with the bootstrap SDK:

```bash
tools/sdks/*-sdk/bin/raya tools/build.ray --mode release --arch arm64 create_sdk runtime
```

`tools/build.ray` runs GN (`tools/gn.ray`) and then ninja for each configuration. Call it directly when you
want another mode, architecture or target.

See also [building for ARM or RISC-V](Building-for-ARM-or-RISC-V.md),
[building the VM for Android](Building-the-VM-for-Android.md) and the cross-build scripts in `tool/`
(`raya_build_linux_x64_on_mac.sh`, `raya_build_mac_x64_on_mac.sh`, `raya_build_win_x64_on_mac.sh`).

### Tips

By default `tools/build.ray` and `tools/test.py` use the debug binaries. Use `--mode=release` (or `-m release`)
for the release VM, or `--mode=all` for debug, release and product. The architecture is set with `--arch=x64` (`-a x64`); `arm`,
`arm64` and `riscv64` are supported too.

Keep the build output on a local file system. The output directory is `out` on Linux, `xcodebuild` on macOS
and `build` on Windows. If your checkout is on a network drive, link `out` to a local directory:

```bash
mkdir -p /usr/local/raya-out/
ln -s -f /usr/local/raya-out/ out
```

<a id="testing"></a>

## Testing

All tests run through `tools/test.py`. Build the `most` and `run_ffi_unit_tests` targets first:

```bash
tools/sdks/*-sdk/bin/raya tools/build.ray --mode release most run_ffi_unit_tests
```

Then run tests by naming a runtime and, optionally, a compiler. Run a suite or a single test by its name or a
prefix:

```bash
python3 tools/test.py -m release -r vm corelib
python3 tools/test.py -m release -r vm corelib/list_test
```

Run tests with the same mode and architecture you built. [Testing](Testing.md) explains configurations, the
selector syntax and the test formats; [testing Raya to JS](Testing-Raya-to-JS.md) covers the JavaScript
compiler.

Before a change lands, `tool/raya_gate.sh` builds the SDK and runs every guarding test (see
[Testing](Testing.md#gate)).

### More examples

Adjust `--arch` and `--tasks` to your machine.

The VM (the JIT configuration is the default for `-r vm`):

```bash
python3 tools/test.py --runtime vm --progress color --arch x64 --mode release --time --tasks 6 language
```

Raya to JS, run in Chrome (Raya to JS is the default compiler for browser runtimes):

```bash
python3 tools/test.py --runtime chrome --progress color --arch x64 --mode release --time --tasks 6 language
```

`--progress` styles the progress output, `--time` prints timing, and `--tasks` sets the number of parallel
tasks. `python3 tools/test.py --help` lists every option.

### Debugging browser tests

To debug a browser test failure, start a local HTTP server that serves the test. A failing test's report
gives the command line for the server after "To retest, run:". With the server running, open the browser
with the command line that starts with `Command[<browser name>]`. The browser's developer tools can set
JavaScript breakpoints, and reloading reruns the test.

If no display is available (for example over ssh), run browser tests under `xvfb`:

```bash
xvfb-run python3 tools/test.py --runtime chrome ...
```

<a id="standalone"></a>

## Building the standalone VM only

Build only the runtime targets with:

```bash
tools/sdks/*-sdk/bin/raya tools/build.ray --mode release runtime
```
