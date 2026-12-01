# Crash Dumps Archiving

The testing framework has support for archiving crash dumps and crashed
binaries for unexpected crashes, for postmortem debugging.

This feature is enabled by passing `--copy-coredumps` to `tools/test.py` and
is supported on Linux, macOS and Windows.

### Known limitations

* We don't archive crash dumps produced by subprocesses (e.g. service tests);
* We don't produce and archive crash dumps for hanged processes.

## Analyzing Dumps

### Linux

```console
$ gdb <binary> <core>
```

If the dump was produced on a machine running a different Linux version than
your development machine, `gdb` might not be able to properly resolve symbols
and unwind the stack by itself.

In this case you can:

* debug the dump on a machine with a matching OS version;
* create a sysroot that matches the operating system that produced the dump
and tell gdb to use that sysroot with the `set sysroot` command.

#### ARM/ARM64

If you have a core produced on an ARM or ARM64 machine and you would like to
inspect it on a non-ARM development machine, then you will need `gdb-multiarch`
and a sysroot that matches the OS version of that machine. Then you can use `set sysroot ...`
and `set architecture ...` to configure `gdb-multiarch` before loading `core`.

### Mac

```console
$ lldb <binary> -c <core>
```

### Windows

WinDBG and CDB ship with the Debugging Tools for Windows in the Windows SDK.

For quick investigation you can do

```console
> cdb.exe -z <coredump.dmp>
...
0:000> !uniqstack
...
```

## Implementation details

Implementation of crash dump archiving consists of two parts:

* Code in the testing framework (`UnexpectedCrashLogger` in
`pkg/test_runner/lib/src/test_progress.ray`) that detects unexpected crashes,
that is situations when test _unexpectedly_ completes with a `Crash` status. In
this case it logs a line about this crash into `unexpected-crashes` file in the
root of the SDK checkout. This line has format `test,pid,binary` and identifies
which test crashed, what was the process id and which binary crashed.
* Code in the Python wrapper around testing framework (see `CoreDumpArchiver`
in `tools/utils.py`) is responsible for
    * Before tests: configuring OS and/or environment to setup crashdump
      archiving in the OS specific way (see classes with names ending at
      `CoreDumpEnabler`);
    * After tests: trying to locate crashdumps written by OS or crash reporting
      library and match those to unexpected crashes reporting by testing
      framework (see classes with names ending at `CoreDumpArchiver`);
    * Selecting a subset of crashdumps and copying those into persistent
      storage.

### Linux

We rely on builtin ability of the OS to generate core files (`man core`) when
the program is terminated abnormally.

We adjust core resource limits to `unlimited` before running tests. See `man setrlimit` for more information (search for `RLIMIT_CORE`).

We verify that `/proc/sys/kernel/core_pattern` is set to `core.%p` which
means that crash dumps would be produced in the current working directory (root of the SDK checkout for most tests) and mangled with the pid of the crashed
process.

Core dump archiving code then uses pids to match unexpected crashes with core
dumps.

See `LinuxCoreDumpArchiver` and `LinuxCoreDumpEnabler` in `tools/utils.py`.

### Mac

Just like on Linux we rely on OS to produce core files (`man core`) and
similarly set core resource limits to `unlimited`.

Core files are also mangled with PID of the crashing process.

The only difference from Linux is that on Mac core files are written into
`/cores` directory instead of current working directory.

See `MacOSCoreDumpArchiver` and `PosixCoreDumpEnabler` in `tools/utils.py`.

### Windows

On Windows we rely on Crashpad
library to produce minidumps of the crashed process, because configuring
builtin crash reporting functionality requires registry changes that are global,
and impossible without Administrator privileges.

Crashpad integration for the `dart.exe` (VM) and `run_vm_tests.exe` binaries is
controlled by the `dart_use_crashpad` GN argument (Windows only), which defines
`DART_USE_CRASHPAD` when compiling `runtime/bin/crashpad.cc`.

If the binary is built with Crashpad integration it checks two environment
variables on startup:

* `DART_CRASHPAD_HANDLER` should contain path to `crashpad_handler.exe`
Crashpad binary that implements out-of-process crash monitoring;
* `DART_CRASHPAD_CRASHES_DIR` should contain path to a folder, which would be
used as Crashpad crash database.

If both variables are set then Crashpad handler will be started. If the handler
catches main binary crashing it would write [minidump](https://docs.microsoft.com/en-us/windows/desktop/debug/minidump-files)
into `%DART_CRASHPAD_CRASHES_DIR%\crashes` from where it would be picked up
by crash archiving machinery.

We match crash dumps to unexpected crashes by parsing them and extracting
process id of the crashed process (see the `tools/minidump.py` library).

See `WindowsCoreDumpEnabler` and `WindowsCoreDumpArchiver` in `tools/utils.py`.

**Note: `DART_CRASHPAD_CRASHES_DIR` is set by `WindowsCoreDumpEnabler` in
`tools/utils.py`, while `DART_CRASHPAD_HANDLER` is set by `TestSuite` in
`pkg/test_runner/lib/src/test_suite.ray`.**

**Note: Crashpad is optimized for end-user crash reporting use case and does not write full crash dumps.**
