// Copyright (c) 2026, the Raya project authors.

// Raya shared libraries: the C side of `raya compile shared`.
//
// libraya_runtime is Raya's AOT runtime as a shared library. A library built
// by `raya compile shared foo.ray` is a small C library with one C function per
// `@pragma('raya:export')` function, linked against libraya_runtime, plus the
// AOT snapshot of foo.ray next to it. The first call starts the VM, runs the
// snapshot's generated main() (which registers every export with
// raya_register_export), and keeps the main isolate alive. Each call then
// enters the isolate on the calling thread, runs the export and exits again.
// Calls from different threads take turns (one mutex).

#include <mutex>

#include "include/dart_api.h"
#include "platform/globals.h"

namespace dart {
namespace bin {
void main(int argc, char** argv);
void SetRayaSharedMode();
Dart_Isolate RayaSharedMainIsolate();
}  // namespace bin
}  // namespace dart

namespace {
constexpr intptr_t kMaxExports = 4096;
void* exports[kMaxExports] = {};
std::once_flag started;
std::recursive_mutex calls;
int start_result = -1;
}  // namespace

extern "C" {

// Called from the snapshot's generated main(), once per export.
DART_EXPORT void raya_register_export(int64_t index, void* function) {
  if (index >= 0 && index < kMaxExports) {
    exports[index] = function;
  }
}

// Starts the VM from the AOT snapshot at [snapshot_path] and runs its main().
// Safe to call more than once; only the first call does anything. Returns 0
// once the VM is up.
DART_EXPORT int raya_shared_start(const char* snapshot_path) {
  std::call_once(started, [snapshot_path] {
    static char program[] = "raya";
    static char* path = strdup(snapshot_path);
    static char* argv[] = {program, path, nullptr};
    dart::bin::SetRayaSharedMode();
    dart::bin::main(2, argv);
    start_result = dart::bin::RayaSharedMainIsolate() != nullptr ? 0 : 1;
  });
  return start_result;
}

// The export registered under [index], or null.
DART_EXPORT void* raya_export(int64_t index) {
  return index >= 0 && index < kMaxExports ? exports[index] : nullptr;
}

// Enter the library's isolate on this thread before calling an export, and
// leave it afterwards. Nested calls (an export calling back into C that calls
// another export) keep the isolate entered.
DART_EXPORT void raya_enter() {
  calls.lock();
  if (Dart_CurrentIsolate() == nullptr) {
    Dart_EnterIsolate(dart::bin::RayaSharedMainIsolate());
  }
}

DART_EXPORT void raya_leave(int was_entered) {
  if (!was_entered && Dart_CurrentIsolate() != nullptr) {
    Dart_ExitIsolate();
  }
  calls.unlock();
}

// Whether this thread is already inside the isolate (for nested calls).
DART_EXPORT int raya_entered() {
  return Dart_CurrentIsolate() != nullptr ? 1 : 0;
}

}  // extern "C"
