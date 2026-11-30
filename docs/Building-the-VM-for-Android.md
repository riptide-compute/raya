# Building the VM for Android

You can build the standalone Raya VM for Android devices and run it from the Android command line.

## Limitations

- The build machine must be an x64 Linux machine or a Mac.
- The target must be a device or emulator that supports the Android NDK.
- The Android VM runs only from the Android command line (`adb shell`).
- It has access to the core libraries only, not to the Android C or Java APIs.
- The Android NDK, SDK and emulator images take about 2 GB of disk space.

<a id="setup"></a>

## One-time setup

Set up a checkout and the bootstrap SDK as described in [Building](Building.md).

The Android NDK and SDK are not vendored in the repository because of their size. Install them and place
them where the build expects them (`build/config/android/config.gni`):

- the NDK at `third_party/android_tools/ndk`
- the SDK at `third_party/android_tools/sdk`

## Building for Android

Build with the bootstrap SDK's `raya` and `--os=android`:

```bash
tools/sdks/*-sdk/bin/raya tools/build.ray --mode=release --arch=arm,arm64,x64,riscv64 --os=android runtime
```

The output is in `out/ReleaseAndroid<ARCH>/` on Linux and `xcodebuild/ReleaseAndroid<ARCH>/` on a Mac (for
example `out/ReleaseAndroidARM64/`).

## Testing the result

Add `adb` to your `PATH`:

```bash
export PATH=$PATH:$PWD/third_party/android_tools/sdk/platform-tools
```

Start an emulator from the SDK (`emulator -avd <name>`), or connect a device (see below).

### Running the VM on an emulator or device

Create a directory on the device:

```bash
adb shell mkdir /data/local/tmp/raya
```

Copy the VM executable (the build target that becomes the SDK's `bin/rayavm`):

```bash
adb push out/ReleaseAndroidARM64/*vm /data/local/tmp/raya/rayavm
```

Create a small test script and copy it over:

```bash
echo 'void main() { print("Hello, world!"); }' > hello.ray
adb push hello.ray /data/local/tmp/raya
```

Run it:

```bash
adb shell /data/local/tmp/raya/rayavm /data/local/tmp/raya/hello.ray
```

```
Hello, world!
```

### Stopping an emulator

List attached devices and emulators with `adb devices`. Stop an emulator with `adb emu kill` when only one
is running, or `adb -s <emulator-name> emu kill` when there are several.

### Using a device

Turn on USB debugging (Settings > Developer options > USB debugging); you may need root on the device. Plug
the device in and check that `adb devices` lists it:

```
List of devices attached
TA23701VKR  device
```

Then copy the VM and the script as above. If an emulator is also running, pass `-d` to `adb` to use the
attached device, or `-s <device-id>` to name it.
