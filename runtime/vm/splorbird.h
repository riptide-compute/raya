// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Splart (SP-011/SP-012/SP-013, Splorbird): iOS code push. A patch is
// bytecode (dart2bytecode in patch mode, from Splart's splorbird_link) whose
// functions replace release functions; they run in the dynamic-modules
// interpreter. No machine code is created or changed. See
// docs/engine/splorbird-ios.md in the SplitClub monorepo.

#ifndef RUNTIME_VM_SPLORBIRD_H_
#define RUNTIME_VM_SPLORBIRD_H_

#include "vm/globals.h"
#include "vm/object.h"

namespace dart {

class Splorbird : public AllStatic {
 public:
  struct Result {
    intptr_t replaced = 0;          // Release functions now running bytecode.
    intptr_t added = 0;             // New functions in release classes.
    intptr_t table_entries = 0;     // Dispatch-table entries redirected.
    intptr_t unboxed_adapted = 0;   // Replaced functions with unboxed ABIs.
    intptr_t calls_rebound = 0;     // Bytecode calls bound to boxed forwarders.
    intptr_t verified_bytecodes = 0;
    int64_t micros = 0;
  };

  // Verifies, loads and applies the patch in [bytes] (a Splorbird bytecode
  // file) to the current isolate group. Must run before the patched code
  // runs (the engine calls it after the snapshot loads, before main). On any
  // problem nothing is redirected and an error is returned; the release keeps
  // running unchanged.
  static ErrorPtr ApplyPatch(Thread* thread,
                             const ExternalTypedData& bytes,
                             Result* result);

#if defined(DART_DYNAMIC_MODULES)
  // InterpretCall (runtime_entry.cc) for a redirected release function with an
  // unboxed calling convention: boxes the raw arguments, runs the bytecode,
  // returns the result raw (int64, or the bits of a double, which the
  // InterpretCall stub also puts in V0).
  static uword InterpretUnboxed(FunctionPtr function,
                                ArrayPtr argdesc,
                                intptr_t argc,
                                ObjectPtr* argv,
                                Thread* thread);

  // Interpreted code must never call AOT code with an unboxed convention with
  // boxed arguments. Returns the boxed dynamic-invocation forwarder the
  // release kept for [target] (an instance method), [target] itself when it
  // takes boxed values (or runs bytecode), or null (the call then fails as a
  // NoSuchMethodError instead of corrupting memory).
  static FunctionPtr BoxedTarget(Zone* zone, const Function& target);
#endif
};

}  // namespace dart

#endif  // RUNTIME_VM_SPLORBIRD_H_
