// Raya (SP-005, #1099 VL8): typed-data element addressing (AOT). Raya is
// SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.

#ifndef RUNTIME_VM_COMPILER_BACKEND_RAYA_ADDRESSING_H_
#define RUNTIME_VM_COMPILER_BACKEND_RAYA_ADDRESSING_H_

#if defined(DART_PRECOMPILED_RUNTIME)
#error "AOT runtime should not use compiler sources (including header files)"
#endif  // defined(DART_PRECOMPILED_RUNTIME)

#include "vm/compiler/backend/flow_graph.h"

namespace dart {

// Gives typed-data accesses through an untagged payload (views, external
// typed data, and so every `StructList` field access) C's addressing: one
// element address per record, and each field a constant displacement from it.
//
// Runs after ExtractNonInternalTypedDataPayloads (LoweringAfterCodeMotion-
// Disabled), when every LoadIndexed/StoreIndexed of a view has its own
// `LoadField(PointerBase.data)` right before it. In each block, between two
// instructions that can trigger GC (the only places a GC-movable payload can
// move):
//
//  1. Payload loads of the same object are shared: the first one is used by
//     every access after it (StructList keeps one view per width, so a
//     record's fields all read one view).
//  2. An access whose index is `x + c` (c a constant, after peeling nested
//     constant adds and subtractions) gets the array
//     `CalculateElementAddress(payload, x, scale)`, shared by every access
//     with the same payload, x and scale, and the constant index c, which the
//     backends fold into the load or store as a displacement.
//
//   before: ldr p, [view, #data]; add t, x, #c; add a, p, t lsl #2; ldr s, [a]
//   after:  ldr p, [view, #data]; add a, p, x lsl #2;  (once per record)
//           ldr s, [a, #4*c]                           (per field)
//
// Same addresses (x*scale + c*scale wraps exactly as (x + c)*scale), same
// accesses in the same order, nothing moved across a GC point: what a program
// observes is unchanged. --no-raya-typed-data-addressing turns it off.
class RayaAddressing : public AllStatic {
 public:
  // Returns true if the graph changed.
  static bool Optimize(FlowGraph* flow_graph);
};

}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_BACKEND_RAYA_ADDRESSING_H_
