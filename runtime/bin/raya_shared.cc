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

#include <atomic>
#include <cstdio>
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

// A shared library has no event loop, so nothing ran the isolate's messages: Finalizer callbacks (which a
// garbage collection posts as messages), timers and microtasks never ran. Raytorch's GPU buffers are returned
// to their pool by a Finalizer, so none ever was, and training leaked 150 MB a step until macOS killed it.
// The VM now tells us when a message arrives, and the outermost call handles the waiting ones as it leaves.
std::atomic<int64_t> pending_messages{0};
void NotifyMessage(Dart_Isolate) {
  pending_messages.fetch_add(1);
}

// Handles messages that arrived before this point (at most a bounded number per call, so a message that posts
// another can't keep one call busy forever; the rest run when a later call leaves).
void HandlePendingMessages() {
  for (int i = 0; i < 256 && pending_messages.load() > 0; i++) {
    pending_messages.fetch_sub(1);
    Dart_EnterScope();
    Dart_Handle result = Dart_HandleMessage();
    if (Dart_IsError(result)) {
      fprintf(stderr, "raya: unhandled error in a message handler: %s\n", Dart_GetError(result));
    }
    Dart_ExitScope();
  }
}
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
  // Start-up runs the library's main() on this thread; if anything in it calls
  // back into the library here, call_once would wait on itself forever. Fail
  // that call instead (the caller reports "cannot start") rather than hang.
  static thread_local bool starting = false;
  if (starting) {
    fprintf(stderr, "raya: %s called back into the library while it was starting\n", snapshot_path);
    return 1;
  }
  std::call_once(started, [snapshot_path] {
    starting = true;
    static char program[] = "raya";
    static char* path = strdup(snapshot_path);
    static char* argv[] = {program, path, nullptr};
    dart::bin::SetRayaSharedMode();
    dart::bin::main(2, argv);
    start_result = dart::bin::RayaSharedMainIsolate() != nullptr ? 0 : 1;
    if (start_result == 0) {
      const bool entered = Dart_CurrentIsolate() != nullptr;
      if (!entered) Dart_EnterIsolate(dart::bin::RayaSharedMainIsolate());
      Dart_SetMessageNotifyCallback(NotifyMessage);
      if (!entered) Dart_ExitIsolate();
    }
    starting = false;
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
    HandlePendingMessages();
    Dart_ExitIsolate();
  }
  calls.unlock();
}

// Whether this thread is already inside the isolate (for nested calls).
DART_EXPORT int raya_entered() {
  return Dart_CurrentIsolate() != nullptr ? 1 : 0;
}

}  // extern "C"
