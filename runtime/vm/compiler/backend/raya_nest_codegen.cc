// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-036): rayaNestDotCodegen / rayaNestPolyCodegen calls become one
// RayaNestInstr each. See raya_nest_codegen.h.

#include "vm/compiler/backend/raya_nest_codegen.h"

#include "vm/compiler/backend/flow_graph.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/compiler_state.h"
#include "vm/flags.h"
#include "vm/object.h"
#include "vm/symbols.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_nest_codegen_compile,
            true,
            "Raya: emit the compiler's own vector code for byte dot products "
            "and polynomial products (AOT, arm64 and x64). Off: the calls to "
            "rayaNestDotCodegen / rayaNestPolyCodegen stay calls (\"not run\").");
DECLARE_FLAG(bool, trace_raya_simd);

bool RayaNestCodegen::TryReplaceStaticCall(FlowGraph* flow_graph,
                                           ForwardInstructionIterator* iterator,
                                           StaticCallInstr* call) {
#if defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)
  if (!FLAG_raya_nest_codegen_compile || !CompilerState::Current().is_aot()) {
    return false;
  }
  const Function& function = call->function();
  if (!function.has_pragma() || !function.is_static()) return false;
  Thread* thread = Thread::Current();
  Zone* zone = flow_graph->zone();
  const String& pragma =
      String::Handle(zone, Symbols::New(thread, "raya:nest-codegen"));
  Object& options = Object::Handle(zone);
  if (!Library::FindPragma(thread, /*only_core=*/false, function, pragma,
                           /*multiple=*/false, &options) ||
      !options.IsString()) {
    return false;
  }
  const char* name = String::Cast(options).ToCString();
  intptr_t kind;
  if (strcmp(name, "dot") == 0) {
    kind = RayaNestInstr::kDot;
  } else if (strcmp(name, "poly") == 0) {
    kind = RayaNestInstr::kPoly;
  } else {
    return false;
  }
  const intptr_t args = RayaNestInstr::ArgCount(kind);
  if (call->type_args_len() != 0 || call->ArgumentCount() != args + 1) {
    return false;
  }
  Definition* code_def = call->ArgumentAt(args)->OriginalDefinition();
  if (!code_def->IsConstant() || !code_def->AsConstant()->value().IsSmi()) {
    return false;
  }
  const intptr_t code = Smi::Cast(code_def->AsConstant()->value()).Value();
  if (code < 0 || code > 3) return false;
  InputsArray inputs(zone, args);
  for (intptr_t i = 0; i < args; i++) {
    inputs.Add(new (zone) Value(call->ArgumentAt(i)));
  }
  auto* instr = new (zone) RayaNestInstr(std::move(inputs), kind, code);
  if (FLAG_trace_raya_simd) {
    THR_Print("RayaNest: %s: inline %s (code %" Pd ")\n",
              flow_graph->function().ToCString(), name, code);
  }
  call->ReplaceWith(instr, iterator);
  return true;
#else
  return false;
#endif
}

}  // namespace dart
