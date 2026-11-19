// Copyright (c) 2026, Riptide. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#include "platform/globals.h"

#if defined(DART_HOST_OS_MACOS) || defined(DART_HOST_OS_LINUX)

#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "vm/unit_test.h"

namespace dart {

// run_vm_tests calls bin::Platform::Initialize() before any test, so the crash
// handler is installed here. It has to be one shot. When the VM binary sits on
// a volume that gets force-unmounted, its code pages (the handler's included)
// can no longer be paged in: every fault then re-entered the handler, faulted
// again, and the process spun in the kernel forever instead of dying
// (2026-11-18: an Evelyn `build apk` burned 4 cores for 32 hours).
//
// The child below recreates that: it makes the handler's page unreadable and
// raises SIGBUS. It must be terminated by a signal, not hang.
VM_UNIT_TEST_CASE(Platform_CrashHandlerDiesWhenItsCodeIsGone) {
  struct sigaction current = {};
  EXPECT_EQ(0, sigaction(SIGBUS, nullptr, &current));
  EXPECT((current.sa_flags & SA_SIGINFO) != 0);
  EXPECT((current.sa_flags & SA_NODEFER) != 0);

  const uintptr_t page_size = static_cast<uintptr_t>(getpagesize());
  const uintptr_t handler = reinterpret_cast<uintptr_t>(current.sa_sigaction);
  void* const handler_page = reinterpret_cast<void*>(handler & ~(page_size - 1));
  const uintptr_t self = reinterpret_cast<uintptr_t>(
      &Dart_TestPlatform_CrashHandlerDiesWhenItsCodeIsGone);
  if ((self & ~(page_size - 1)) == (handler & ~(page_size - 1))) {
    OS::PrintErr("Skipped: the test shares a code page with the handler.\n");
    return;
  }

  const pid_t child = fork();
  if (child == 0) {
    // Only async-signal-safe calls from here on.
    mprotect(handler_page, page_size, PROT_NONE);
    raise(SIGBUS);
    _exit(0);
  }
  EXPECT(child > 0);

  int status = 0;
  pid_t done = 0;
  for (int i = 0; i < 100 && done == 0; i++) {  // Up to 10 seconds.
    done = waitpid(child, &status, WNOHANG);
    if (done == 0) usleep(100 * 1000);
  }
  if (done == 0) {
    kill(child, SIGKILL);
    waitpid(child, &status, 0);
    FAIL("the crash handler kept re-entering itself (child spun for 10s)");
  }
  EXPECT(WIFSIGNALED(status));
}

}  // namespace dart

#endif
