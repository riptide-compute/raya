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
// A web whose instance escapes (a call, a store, `identical`, a return) is
// split too when the class declares its own `operator ==`, isn't generic,
// extends Object and has only final, non-late fields: the instance is
// re-allocated from the field phis before the first escaping use in each
// block (--sc-value-rematerialize). Semantics: `==` is always the class's own,
// so it can't change; `identical` on value-class instances is unspecified (a
// re-allocated value may not be identical to the one that flowed in), as for
// numbers. A class without its own `==` keeps identity: escaping webs of it
// are left alone. The allocations left with only initializing stores are removed by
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
