# The C API

Native code talks to the Raya runtime through a C API: it posts messages to Raya ports, holds Raya objects through
handles and, for embedders, starts and runs isolates. The headers ship in the SDK's `include/` folder, next to
`bin/raya`. This page covers which header to use, how to call the API from a library loaded through `raya:ffi`, and
the names.

- [The headers](#the-headers)
- [Calling the API from an FFI library](#calling-the-api-from-an-ffi-library)
- [Names](#names)
- [Only the Raya headers](#only-the-raya-headers)

## The headers

| Header | What it declares |
|---|---|
| `raya_api_dl.h` + `raya_api_dl.c` | The dynamically linked subset for native libraries loaded by a Raya program: ports, messages, errors, handles, scopes. Start here. |
| `raya_native_api.h` | `Raya_CObject` messages and native ports; callable from any thread |
| `raya_api.h` | The full embedding API: isolates, handles, scopes, objects, strings, lists, typed data, snapshots |
| `raya_tools_api.h` | Service protocol, timeline and heap snapshot hooks for embedders and tools |
| `raya_version.h` | `RAYA_API_DL_MAJOR_VERSION` and `RAYA_API_DL_MINOR_VERSION` |

Add the SDK's `include/` folder to your include path (`-I<sdk>/include`).

## Calling the API from an FFI library

A library loaded with `DynamicLibrary.open` (or bound with `@Native`) does not link against the runtime. It gets
the runtime's functions at startup instead: compile `raya_api_dl.c` into the library, then hand it
`NativeApi.initializeApiDLData` once.

```c
#include "raya_api_dl.h"

RAYA_EXPORT intptr_t init_raya(void* data) {
  return Raya_InitializeApiDL(data);  /* 0 on success, -1 on a major version mismatch */
}

RAYA_EXPORT bool send_answer(Raya_Port_DL port) {
  Raya_CObject message;
  message.type = Raya_CObject_kInt32;
  message.value.as_int32 = 42;
  return Raya_PostCObject_DL(port, &message);
}
```

```sh
clang -shared -fPIC -I"$SDK/include" -o libanswer.dylib answer.c "$SDK/include/raya_api_dl.c"
```

On the Raya side:

```raya
import 'raya:ffi';
import 'raya:isolate';

final lib = DynamicLibrary.open('libanswer.dylib');
final init = lib.lookupFunction<IntPtr Function(Pointer<Void>), int Function(Pointer<Void>)>('init_raya');
final send = lib.lookupFunction<Bool Function(Int64), bool Function(int)>('send_answer');

void main() {
  if (init(NativeApi.initializeApiDLData) != 0) throw StateError('C API version mismatch');
  final port = ReceivePort();
  port.listen((message) {
    print(message); // 42
    port.close();
  });
  send(port.sendPort.nativePort);
}
```

`Raya_*_DL` functions are function pointers filled in by `Raya_InitializeApiDL`; calling one before that crashes.
The functions in `raya_native_api.h` (posting messages, native ports) work on any thread. The rest work only on a
thread that has entered an isolate, inside a scope.

Versioning: the major version changes when a `_DL` signature changes, and `Raya_InitializeApiDL` then refuses to
initialize. The minor version grows when functions are added; compare `NativeApi.minorVersion` with
`RAYA_API_DL_MINOR_VERSION` before calling a function newer than the runtime you run on.

If the library is a Windows DLL or must export its symbols with default visibility, define `RAYA_SHARED_LIB` before
including any `raya_*.h` header (`-DRAYA_SHARED_LIB`).

From Raya code, `raya:ffi` names the message types `Raya_CObject` and `Raya_NativeMessageHandler`.

## Names

Every public name uses the `Raya_` prefix (macros use `RAYA_`):

| Kind | Examples |
|---|---|
| Functions | `Raya_NewInteger`, `Raya_IsError`, `Raya_EnterScope`, `Raya_PostCObject` |
| `_DL` function pointers | `Raya_PostCObject_DL`, `Raya_NewNativePort_DL`, `Raya_InitializeApiDL` |
| Types | `Raya_Handle`, `Raya_Port`, `Raya_CObject`, `Raya_NativeFunction`, `Raya_FinalizableHandle` |
| Enumerators | `Raya_CObject_kInt32`, `Raya_TypedData_kUint8` |
| Macros | `RAYA_EXPORT`, `RAYA_API_DL_MAJOR_VERSION`, `RAYA_INITIALIZE_PARAMS_CURRENT_VERSION` |

The names hold all the way down to the symbols:

- **Functions**: `bin/rayavm` and `bin/rayaaotruntime` (and executables built by `raya compile exe`) export every
  function of `raya_api.h`, `raya_native_api.h` and `raya_tools_api.h` under its `Raya_` name, so a library may
  also call them directly (on Linux the names resolve when the library loads; on macOS link with
  `-undefined dynamic_lookup`; on Windows `bin/rayavm.lib` imports them from `rayavm.exe`, so prefer the `_DL`
  calls for a DLL that must also load into a `raya compile exe` program).
- **The `_DL` table**: `NativeApi.initializeApiDLData` lists each function under its `Raya_` name, and
  `Raya_InitializeApiDL` (in `raya_api_dl.c`) looks those entries up. It returns -1 if the runtime has none.

## Only the Raya headers

`include/` contains Raya's C API and nothing else: the five `raya_*.h` headers, `raya_api_dl.c` and
`internal/raya_api_dl_impl.h` (included by `raya_api_dl.c`). No compatibility headers ship. The headers are
self-contained: each declares its names directly and includes only other `raya_*.h` files, so `-I<sdk>/include`
is all a build needs.

The headers are generated from the runtime's sources by `tool/raya_gen_c_api.py`.
`runtime/tests/raya_c_api/check.sh` compiles each one on its own in C and C++ and checks the types have the
runtime's sizes; `runtime/tests/raya_c_api/extension/run.sh <sdk>` builds a native extension with only the SDK's
`include/` and loads it from a Raya program under the JIT VM and as an AOT executable. The release gate runs it on
every platform's zip.
