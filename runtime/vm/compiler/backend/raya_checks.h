// Raya (SP-006): bounds-check elimination by loop versioning and check
// combining (AOT). Raya is SplitClub's fork of the Dart SDK; see
// RAYA_PATCHES.md.

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_CHECKS_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_CHECKS_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/compiler/backend/flow_graph.h"

namespace dart {

// Removes bounds checks from hot AOT loops without changing what a program
// observes: every check either provably passes, or still runs.
//
// Loop versioning (--raya-loop-versioning). For a loop whose bounds checks have
// an index that is an affine function of the loop's inductions (or has a
// constant range) and a length defined before the loop, one guard is computed
// in the preheader: "every index the loop can produce is in range". The loop
// is cloned. When the guard holds the clone runs, with those checks removed;
// otherwise the original loop runs, with every check, and throws exactly where
// it did before (same iteration, same index, same side effects first).
//
//   for (i = s; i < n; i++) a[k*i + d]    guard: k*s + d >= 0, k*(n-1) + d < a.length
//
// Range analysis facts are only used for values whose constant range they
// give; affine bounds come from induction-variable analysis.
//
// Check combining (--raya-check-combining). In one block, checks on the same
// length whose indices are `base + c` for constants c, with nothing between
// them that can throw or write memory, are replaced by one guard on the
// smallest and largest index. When the guard fails a slow path runs the
// original checks in their original order, so the RangeError (index and
// message) is the one the program would have thrown.
//
// Both run after EliminateEnvironments (no deoptimization in AOT, no
// environments outside try blocks), and skip try blocks.
class RayaChecks : public AllStatic {
 public:
  // Returns true if the graph changed.
  static bool Optimize(FlowGraph* flow_graph);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_CHECKS_H_
