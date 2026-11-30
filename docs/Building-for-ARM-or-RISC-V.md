# Building for ARM or RISC-V

The Raya VM runs on ARM and RISC-V processors on Linux and Android. This page explains how to build the VM and
SDK for those targets. Set up a checkout and the bootstrap SDK first, as described in [Building](Building.md).

In the commands below, `raya` is the bootstrap SDK's `raya` (`tools/sdks/*-sdk/bin/raya`), run from the root of
the checkout.

## Cross-compiling

The build's clang (under `buildtools/`) can target x64, ARM, ARM64 and RISCV64 from an x64 or ARM64 host, so
for those cases you don't need a cross-compiler of your own. For other cases, such as building on a RISCV64
host or targeting RISCV32, install a toolchain yourself.

### Linux

On Debian or Ubuntu you can install GCC cross-compilers:

```bash
sudo apt-get install g++-x86-64-linux-gnu     # to target x64
sudo apt-get install g++-arm-linux-gnueabihf  # to target arm
sudo apt-get install g++-aarch64-linux-gnu    # to target arm64
sudo apt-get install g++-riscv64-linux-gnu    # to target riscv64
```

### Android

Follow the one-time setup in [Building the VM for Android](Building-the-VM-for-Android.md#setup).

## Building

### Linux

With the default Debian/Ubuntu toolchains:

```bash
raya tools/build.ray --no-clang --mode release --arch arm create_sdk
raya tools/build.ray --no-clang --mode release --arch arm64 create_sdk
raya tools/build.ray --no-clang --mode release --arch riscv64 create_sdk
```

Replace `create_sdk` with `runtime` to build only the VM, without an SDK. This also builds a VM that targets
the host, which is used to generate parts of the SDK.

To use a different toolchain, pass its prefix with `-t` (`--toolchain-prefix`). If your gcc is
`/path/to/toolchain/prefix-gcc`:

```bash
raya tools/build.ray --no-clang -m release -a arm -t arm=/path/to/toolchain/prefix create_sdk
raya tools/build.ray --no-clang -m release -a arm64 -t arm64=/path/to/toolchain/prefix create_sdk
raya tools/build.ray --no-clang -m release -a riscv32 -t riscv32=/path/to/toolchain/prefix create_sdk
raya tools/build.ray --no-clang -m release -a riscv64 -t riscv64=/path/to/toolchain/prefix create_sdk
```

### Android

The standalone VM can also target Android:

```bash
raya tools/build.ray --mode=release --arch=arm --os=android create_sdk
raya tools/build.ray --mode=release --arch=arm64 --os=android create_sdk
raya tools/build.ray --mode=release --arch=riscv64 --os=android create_sdk
```

### Debian packages

Build Debian packages for ARM or RISC-V with:

```bash
raya tools/build.ray --mode=release --arch=arm,arm64,riscv64 debian_package
```

## Testing

Tests can run without the target hardware by using QEMU:

```bash
sudo apt install qemu-user libc6-armhf-cross libc6-arm64-cross libc6-riscv64-cross
raya tools/build.ray --mode release --arch arm,arm64,riscv64 runtime
python3 tools/test.py --mode release --arch arm,arm64,riscv64 --use-qemu lib
```
