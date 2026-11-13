// Splart (SP-002): value classes, `@pragma('sc:value')`.
// Splart is SplitClub's fork of the Dart SDK; see SPLART_PATCHES.md.

#ifndef RUNTIME_VM_COMPILER_BACKEND_SC_VALUE_H_
#define RUNTIME_VM_COMPILER_BACKEND_SC_VALUE_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/compiler/backend/flow_graph.h"

namespace dart {

// Splits phis that merge instances of an `@pragma('sc:value')` class into one
// phi per loaded field, so that loop-carried values stop forcing an
// allocation per iteration.
//
// A web of phis (phis connected through their inputs) qualifies when:
//   - every non-phi input is an AllocateObject of the class, with an
//     initializing store for every loaded field, or a constant instance of it;
//   - every use of a phi in the web is another phi of the web, a LoadField of a
//     final field of the class, or an environment that EliminateEnvironments
//     will drop (no uses inside try blocks).
//
// Because the fields are final, the transformation cannot be observed even
// without value semantics; the pragma opts the class in and promises that
// identity does not matter, which later phases rely on to re-materialize at
// escapes. The allocations left with only initializing stores are removed by
// CSE (load forwarding) and AllocationSinking.
//
// AOT only for now: in JIT the phi may be needed by a deoptimization
// environment, which would need a MaterializeObject.
class ScValuePhiSplitting : public AllStatic {
 public:
  // Returns true if the graph changed.
  static bool Optimize(FlowGraph* flow_graph);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_SC_VALUE_H_
