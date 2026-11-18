// Raya (SP-002): value classes, `@pragma('raya:value')`, and records.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_VALUE_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_VALUE_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/compiler/backend/flow_graph.h"

namespace dart {

// Removes the allocations of identity-free values from hot paths. A value is
// an instance of an `@pragma('raya:value')` class (Class::is_raya_value_class) or
// a record (records have no identity in the language: `identical` on them is
// unspecified, `==` is field-wise).
//
// 1. Phi splitting. A web of phis (phis connected through their inputs) of
//    one value kind (the same value class, or records of the same shape) is
//    replaced by one phi per field when:
//      - every non-phi input is an allocation of that kind with an
//        initializing store (or input) for every field, or a constant of it;
//      - every use of a phi in the web is another phi of the web, a load of a
//        field, an environment that EliminateEnvironments will drop (no uses
//        inside try blocks), or an escape (a call, a store, a return, ...).
//    Where the instance escapes it is re-allocated from the field phis before
//    the first escaping use in each block (--raya-value-rematerialize; value
//    classes only when they can be re-allocated unobservably: their own `==`,
//    not generic, extending Object, final non-late fields, which the front
//    end guarantees for `@pragma('raya:value')`). Splitting repeats until no web
//    is left, so values of values (a field phi that merges instances) split
//    too (--raya-value-max-rounds).
//
// 2. Escape sinking (--raya-value-sink-escapes). An allocation of a value whose
//    uses are its initializing stores, field loads and escapes in blocks other
//    than its own is re-allocated at those escapes instead, when no escaping
//    block can reach another (or itself) without passing the allocation
//    again: a path never allocates more than before, and the paths that don't
//    escape (typically the hot one) no longer allocate. The original
//    allocation then has only initializing stores and loads, and
//    AllocationSinking removes it.
//
// Semantics: `==` is always the value's own, so neither step can change it;
// `identical` on a value is unspecified (a re-allocated value may not be
// identical to the one that flowed in), as for numbers and records.
//
// AOT only for now: in JIT the phi may be needed by a deoptimization
// environment, which would need a MaterializeObject.
class RayaValuePhiSplitting : public AllStatic {
 public:
  // Returns true if the graph changed.
  static bool Optimize(FlowGraph* flow_graph);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_VALUE_H_
