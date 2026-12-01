// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-037): wide integer intrinsics. See raya_int_wide.h.

#include "vm/compiler/backend/raya_int_wide.h"

#include "vm/compiler/backend/flow_graph.h"
#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/locations.h"
#include "vm/flags.h"
#include "vm/object.h"
#include "vm/symbols.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_int_intrinsics,
            true,
            "Raya: replace calls to @pragma('raya:intrinsic') functions "
            "(raya:math mulHigh, mulHighUnsigned) by one instruction "
            "(arm64 and x64).");
DECLARE_FLAG(bool, trace_raya_simd);

int64_t RayaMulHighInstr::Compute(int64_t a, int64_t b, bool is_unsigned) {
  // Portable (no __int128): 32-bit halves, the same as the Raya fallback.
  const uint64_t ua = static_cast<uint64_t>(a), ub = static_cast<uint64_t>(b);
  const uint64_t a0 = ua & 0xFFFFFFFFu, a1 = ua >> 32;
  const uint64_t b0 = ub & 0xFFFFFFFFu, b1 = ub >> 32;
  const uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
  const uint64_t middle = (p00 >> 32) + (p01 & 0xFFFFFFFFu) + (p10 & 0xFFFFFFFFu);
  uint64_t high = p11 + (p01 >> 32) + (p10 >> 32) + (middle >> 32);
  if (!is_unsigned) {
    if (a < 0) high -= ub;
    if (b < 0) high -= ua;
  }
  return static_cast<int64_t>(high);
}

bool RayaIntWide::TryReplaceStaticCall(FlowGraph* flow_graph,
                                       ForwardInstructionIterator* iterator,
                                       StaticCallInstr* call) {
#if defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)
  if (!FLAG_raya_int_intrinsics) return false;
  const Function& function = call->function();
  if (!function.has_pragma() || !function.is_static() ||
      function.IsGeneric() || function.HasOptionalParameters() ||
      function.NumParameters() != 2 || call->ArgumentCount() != 2 ||
      call->type_args_len() != 0) {
    return false;
  }
  Thread* thread = Thread::Current();
  Zone* zone = flow_graph->zone();
  const String& pragma =
      String::Handle(zone, Symbols::New(thread, "raya:intrinsic"));
  Object& options = Object::Handle(zone);
  if (!Library::FindPragma(thread, /*only_core=*/false, function, pragma,
                           /*multiple=*/false, &options) ||
      !options.IsString()) {
    return false;
  }
  const char* name = String::Cast(options).ToCString();
  bool is_unsigned;
  if (strcmp(name, "mulhi.s64") == 0) {
    is_unsigned = false;
  } else if (strcmp(name, "mulhi.u64") == 0) {
    is_unsigned = true;
  } else {
    return false;
  }
  AbstractType& type = AbstractType::Handle(zone);
  for (intptr_t i = 0; i < 2; i++) {
    type = function.ParameterTypeAt(i);
    if (type.IsNullable() || !type.IsIntType()) return false;
  }
  type = function.result_type();
  if (type.IsNullable() || !type.IsIntType()) return false;
  auto* instr = new (zone)
      RayaMulHighInstr(new (zone) Value(call->ArgumentAt(0)),
                       new (zone) Value(call->ArgumentAt(1)), is_unsigned,
                       call->deopt_id());
  if (FLAG_trace_raya_simd) {
    THR_Print("RayaIntWide: %s -> %s\n", function.ToCString(), name);
  }
  call->ReplaceWith(instr, iterator);
  return true;
#else
  return false;
#endif
}

#define __ compiler->assembler()->

#if defined(TARGET_ARCH_ARM64)

LocationSummary* RayaMulHighInstr::MakeLocationSummary(Zone* zone,
                                                       bool opt) const {
  LocationSummary* locs = new (zone)
      LocationSummary(zone, /*input_count=*/2, /*temp_count=*/0,
                      LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresRegister());
  return locs;
}

void RayaMulHighInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register left = locs()->in(0).reg();
  const Register right = locs()->in(1).reg();
  const Register out = locs()->out(0).reg();
  if (is_unsigned()) {
    __ umulh(out, left, right);
  } else {
    __ smulh(out, left, right);
  }
}

#elif defined(TARGET_ARCH_X64)

// MUL / IMUL r64: RDX:RAX = RAX * r64. The left operand comes in RAX; the
// high word, RDX, is moved to RAX (the result, same as the first input).
LocationSummary* RayaMulHighInstr::MakeLocationSummary(Zone* zone,
                                                       bool opt) const {
  LocationSummary* locs = new (zone)
      LocationSummary(zone, /*input_count=*/2, /*temp_count=*/1,
                      LocationSummary::kNoCall);
  locs->set_in(0, Location::RegisterLocation(RAX));
  locs->set_in(1, Location::RequiresRegister());
  locs->set_temp(0, Location::RegisterLocation(RDX));
  locs->set_out(0, Location::SameAsFirstInput());
  return locs;
}

void RayaMulHighInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register right = locs()->in(1).reg();
  ASSERT(locs()->in(0).reg() == RAX);
  ASSERT(locs()->temp(0).reg() == RDX);
  ASSERT(locs()->out(0).reg() == RAX);
  ASSERT(right != RDX);  // RAX is fine: both inputs are then the same value.
  if (is_unsigned()) {
    __ mulq(right);
  } else {
    __ imulq(right);
  }
  __ movq(RAX, RDX);
}

#endif

#undef __

}  // namespace dart
