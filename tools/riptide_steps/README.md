# riptide_steps

The engine build's script executable on the Mac: Raya ports of the Python scripts GN runs as build
steps (patch 22d in `EVELYN_PATCHES.md`). `tools/gn` passes
`--script-executable=tools/riptide_steps/.bin/riptide-steps`, so every `action()`, `exec_script()` and
the Swift tool run as `riptide-steps <script> [args...]`, and the binary runs the script's port
in-process. It is compiled ahead of time (one start-up per step, no VM) by
`raya tool/evelyn_hooks.ray riptide-steps`, which `gclient runhooks` and `tools/gn` both run when the
binary is missing or older than its sources.

## What runs where

- **Our steps** live in `steps/` and our GN files name the `.ray` directly: `gn_run_binary`, `xxd`,
  `metal_library`, `zip`, `cp`, `swiftc` (the Swift tool), `install_framework_headers`,
  `create_xcframework`, `create_macos_binary`, `copy_info_plist`, `package_framework`, `gen_executable_call`,
  `dart_pkg`. The Android build's steps are in `steps/android` (`javac`, `create_flutter_jar`,
  `generate_pom_file`, `gen_javadoc`, `gen_android_buildconfig`, `android_illegal_imports`,
  `android_artifacts`); their Python originals, Chromium's `build/android/gyp` included, are deleted.
- **Third-party steps** keep their `.py` paths, because their `BUILD.gn` files come from Raya's tree and
  from Google's ANGLE, Vulkan, SwiftShader and SPIRV-Tools checkouts. The debug and test builds add
  Chromium's `build/write_buildflag_header.py`, Perfetto's, binaryen's, glslang's extension headers and
  SPIRV-Tools' `update_build_version.py`. `riptide_steps.ray` maps each
  path to its port in `steps/dart`, `steps/angle`, `steps/vulkan` and `steps/spirv`. The `.py` files
  stay on disk as GN inputs; nothing runs them.
- **Anything else** (a script without a port, vpython flags, a host other than macOS) goes to
  `tools/riptide-python`. `RIPTIDE_STEPS_STRICT=1` turns that into an error: the guard builds with it
  to prove no build step needs Python.

Each port writes what its Python script wrote: same paths (`common/pypath.ray` is posixpath), same
argument parsing (`common/pyargs.ray`, argparse's abbreviations included), `json.dumps` output,
`shutil` copy semantics (fresh mtime, mode only, no extended attributes), zipfile's archive layout.
`common/posix.ray` reaches libc through FFI for stat, chmod, chflags and utimensat.

## Changing a step

Edit the `.ray`; until the binary is rebuilt, `riptide-steps` notices its sources are newer and runs
the step from source on the bootstrap Raya, so a build never uses a stale port. Check with:

    raya --packages=../../third_party/dart/tools/empty_package_config.json test/unit.ray
    raya analyze --packages=../../third_party/dart/tools/empty_package_config.json .
