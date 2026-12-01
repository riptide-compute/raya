// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-037): wide integer intrinsics.
//
// A static function carrying @pragma('raya:intrinsic', '<op>') with the
// signature `int f(int a, int b)` is replaced at its call sites by one
// instruction (optimized JIT and AOT, arm64 and x64; --raya-int-intrinsics,
// default on). Its Raya body is the fallback everywhere else, so it must
// compute the same result. The ops:
//
//   mulhi.s64  high 64 bits of the signed 128-bit product   SMULH | IMUL
//   mulhi.u64  high 64 bits of the unsigned 128-bit product UMULH | MUL
//
// The public API is raya:math mulHigh / mulHighUnsigned.

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_INT_WIDE_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_INT_WIDE_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/allocation.h"

namespace dart {

class FlowGraph;
class ForwardInstructionIterator;
class StaticCallInstr;

class RayaIntWide : public AllStatic {
 public:
  static bool TryReplaceStaticCall(FlowGraph* flow_graph,
                                   ForwardInstructionIterator* iterator,
                                   StaticCallInstr* call);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_INT_WIDE_H_
