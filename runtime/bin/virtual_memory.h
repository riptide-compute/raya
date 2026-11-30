// Copyright (c) 2021, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#ifndef RUNTIME_BIN_VIRTUAL_MEMORY_H_
#define RUNTIME_BIN_VIRTUAL_MEMORY_H_

#include "platform/allocation.h"
#include "platform/globals.h"

namespace dart {
namespace bin {

class VirtualMemory {
 public:
  enum Protection {
    kNoAccess,
    kReadOnly,
    kReadWrite,
    kReadExecute,
    kReadWriteExecute
  };

  // The reserved memory is unmapped on destruction.
  ~VirtualMemory();

  void release() {
    address_ = nullptr;
    size_ = 0;
  }

  uword start() const { return reinterpret_cast<uword>(address_); }
  uword end() const { return reinterpret_cast<uword>(address_) + size_; }
  void* address() const { return address_; }
  intptr_t size() const { return size_; }

  // Changes the protection of the virtual memory area.
  static void Protect(void* address, intptr_t size, Protection mode);
  void Protect(Protection mode) { return Protect(address(), size(), mode); }

  // Reserves and commits a virtual memory segment with size. If a segment of
  // the requested size cannot be allocated, nullptr is returned.
  static VirtualMemory* Allocate(intptr_t size,
                                 bool is_executable,
                                 const char* name);

#if defined(DART_HOST_OS_MACOS) && !defined(DART_HOST_OS_IOS)
  // Reserves and commits a read-write segment that parts of may later become
  // executable (mprotect to read-execute after code is copied in): a MAP_JIT
  // mapping. Since macOS 27 the kernel kills a process that executes a page of
  // a plain anonymous mapping that was writable before, so the ELF loader
  // reserves the image with this. (MAP_JIT can't be combined with MAP_FIXED,
  // so the code pages can't be re-mapped later inside a plain reservation.)
  // MAP_JIT needs the com.apple.security.cs.allow-jit entitlement under the
  // hardened runtime; without it this falls back to a plain reservation.
  static VirtualMemory* AllocateCodeImage(intptr_t size, const char* name);
#endif

  static void Init() { page_size_ = CalculatePageSize(); }

  // Returns the cached page size. Use only if Init() has been called.
  static intptr_t PageSize() {
    ASSERT(page_size_ != 0);
    return page_size_;
  }

 private:
  static intptr_t CalculatePageSize();

  // These constructors are only used internally when reserving new virtual
  // spaces. They do not reserve any virtual address space on their own.
  VirtualMemory(void* address, size_t size) : address_(address), size_(size) {}

  void* address_;
  size_t size_;

  static uword page_size_;

  DISALLOW_IMPLICIT_CONSTRUCTORS(VirtualMemory);
};

}  // namespace bin
}  // namespace dart

#endif  // RUNTIME_BIN_VIRTUAL_MEMORY_H_
