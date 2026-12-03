// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-040): float64 / int64 vectors in AOT code. See raya_vec.h.

#include "vm/compiler/backend/raya_vec.h"

#include "vm/compiler/backend/flow_graph.h"
#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/compiler_state.h"
#include "vm/flags.h"
#include "vm/object.h"
#include "vm/object_store.h"
#include "vm/symbols.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_vec,
            true,
            "Raya: compile the raya:typed_data Float64x2Ops / Float64x4 / "
            "Float64x8 / Int64xN ops and raya:math fma to vector "
            "instructions (AOT). Off: their Raya bodies run.");
DEFINE_FLAG(charp,
            raya_simd_x64_isa,
            "sse2",
            "Raya: the x64 CPUs AOT vector code is for: sse2 (any x86-64), "
            "sse4 (SSE4.2), avx2 (AVX2 and FMA), avx512 (AVX-512 F, DQ, VL) "
            "or native (this machine), like -march; native:<isa> is this "
            "machine's best up to <isa>. Code for avx2 or avx512 needs a CPU "
            "with them.");
DECLARE_FLAG(bool, trace_raya_simd);

#define TRACE(...)                                                             \
  do {                                                                         \
    if (FLAG_trace_raya_simd) THR_Print(__VA_ARGS__);                          \
  } while (false)

const char* RayaVecOpInstr::OpName(Op op) {
  switch (op) {
#define RAYA_VEC_OP_NAME(name, n)                                              \
  case k##name:                                                                \
    return #name;
    RAYA_VEC_OP_LIST(RAYA_VEC_OP_NAME)
#undef RAYA_VEC_OP_NAME
    default:
      return "?";
  }
}

Representation RayaVecOpInstr::representation() const {
  switch (op()) {
    case kFLane:
    case kFSum:
    case kFMinLane:
    case kFMaxLane:
    case kScalarFma:
      return kUnboxedDouble;
    case kILane:
    case kISum:
      return kUnboxedInt64;
    default:
      return VecRep(width_);
  }
}

Representation RayaVecOpInstr::RequiredInputRepresentation(
    intptr_t idx) const {
  switch (op()) {
    case kFSplat:
    case kFMake:
    case kScalarFma:
      return kUnboxedDouble;
    case kISplat:
    case kIMake:
      return kUnboxedInt64;
    default:
      return VecRep(width_);
  }
}

static CompileType VecType(intptr_t width) {
  // A 16-byte register is also how the VM unboxes a Float64x2, so where one
  // is a Float64x2 value it boxes to that class.
  return width == 16 ? CompileType::FromCid(kFloat64x2Cid)
                     : CompileType::Dynamic();
}

CompileType RayaVecOpInstr::ComputeType() const {
  const Representation rep = representation();
  if (rep == kUnboxedDouble) return CompileType::FromCid(kDoubleCid);
  if (rep == kUnboxedInt64) return CompileType::Int();
  return VecType(width_);
}

CompileType RayaVecUnboxInstr::ComputeType() const {
  return VecType(width_);
}

CompileType RayaVecLoadInstr::ComputeType() const {
  return VecType(width_);
}

CompileType RayaVecGatherInstr::ComputeType() const {
  return VecType(width_);
}

CompileType RayaVecBoxInstr::ComputeType() const {
  return CompileType(CompileType::kCannotBeNull, CompileType::kCannotBeSentinel,
                     cls_.id(), nullptr);
}

Definition* RayaVecUnboxInstr::Canonicalize(FlowGraph* flow_graph) {
  Definition* def = value()->definition()->OriginalDefinition();
  if (auto* box = def->AsRayaVecBox()) {
    if (box->width() == width_ && piece_ < box->InputCount() &&
        box->offset() + piece_ * width_ == offset_) {
      return box->InputAt(piece_)->definition();
    }
  }
  return this;
}

// The matcher and builder are only compiled where the vectors are lowered
// (on other targets TryReplaceStaticCall keeps every call).
#if defined(TARGET_ARCH_X64) || defined(TARGET_ARCH_ARM64)

namespace {

// ---------------------------------------------------------------------------
// The types.

enum class Lane : uint8_t { kFloat, kInt };

// A Float64x2 (the VM's class), Float64x4, Float64x8, Int64x2, Int64x4 or
// Int64x8.
struct VecClass {
  Lane lane = Lane::kFloat;
  intptr_t lanes = 0;
  bool core = false;      // Float64x2: the VM's boxed class
  intptr_t offset = 0;    // byte offset of lane 0's field
  const Class* cls = nullptr;
};

// A vector class: `lanes` (2, 4 or 8) unboxed fields of one type (double or
// int), in order and adjacent, as raya:typed_data's Float64x4 ... Int64x8.
// Identified by its layout, not by name (an obfuscated snapshot renames
// names); a class elsewhere with that layout whose methods carry the
// raya:simd pragmas is one too (the pragma says what each method computes).
bool ClassLayout(Zone* zone, const Class& cls, VecClass* out) {
  if (cls.IsNull() || cls.is_abstract()) {
    return false;
  }
  const Array& fields = Array::Handle(zone, cls.fields());
  Field& field = Field::Handle(zone);
  AbstractType& type = AbstractType::Handle(zone);
  intptr_t n = 0;
  intptr_t first = -1;
  Lane lane = Lane::kFloat;
  for (intptr_t i = 0; i < fields.Length(); i++) {
    field ^= fields.At(i);
    if (field.is_static()) continue;
    if (!field.is_unboxed()) return false;
    type = field.type();
    Lane l;
    if (type.IsDoubleType()) {
      l = Lane::kFloat;
    } else if (type.IsIntType()) {
      l = Lane::kInt;
    } else {
      return false;
    }
    if (n == 0) {
      lane = l;
      first = field.TargetOffset();
    } else if (l != lane || field.TargetOffset() != first + 8 * n) {
      return false;
    }
    n++;
  }
  if (n != 2 && n != 4 && n != 8) return false;
  out->lane = lane;
  out->lanes = n;
  out->core = false;
  out->offset = first;
  out->cls = &Class::ZoneHandle(zone, cls.ptr());
  return true;
}

bool TypeLayout(Zone* zone, const AbstractType& type, VecClass* out) {
  if (type.IsNull() || type.IsNullable() || !type.IsType()) return false;
  if (type.IsFloat64x2Type()) {
    out->lane = Lane::kFloat;
    out->lanes = 2;
    out->core = true;
    out->offset = 0;
    out->cls = nullptr;
    return true;
  }
  return ClassLayout(zone, Class::Handle(zone, type.type_class()), out);
}

// The parameter / result kinds of an op.
enum class P : uint8_t {
  kSelf,     // the op's own vector type
  kOther,    // the other lane kind, same lane count (a mask, a float result)
  kDouble,
  kInt,
  kConstInt,  // an int that must be a compile-time constant (shifts, lanes)
  kF64List,
  kI64List,
  kVoid,
};

struct Sig {
  const char* op;
  Lane lane;          // the lane kind of the type named in the pragma
  int8_t nparams;     // -1: `lanes` doubles / ints (make)
  P params[4];
  P result;
};

#define F Lane::kFloat
#define I Lane::kInt
const Sig kSigs[] = {
    {"make", F, -1, {}, P::kSelf},
    {"splat", F, 1, {P::kDouble}, P::kSelf},
    {"zero", F, 0, {}, P::kSelf},
    {"load", F, 2, {P::kF64List, P::kInt}, P::kSelf},
    {"gather", F, 3, {P::kF64List, P::kOther, P::kInt}, P::kSelf},
    {"store", F, 3, {P::kSelf, P::kF64List, P::kInt}, P::kVoid},
    {"lane", F, 2, {P::kSelf, P::kConstInt}, P::kDouble},
    {"add", F, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"sub", F, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"mul", F, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"div", F, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"min", F, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"max", F, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"neg", F, 1, {P::kSelf}, P::kSelf},
    {"abs", F, 1, {P::kSelf}, P::kSelf},
    {"sqrt", F, 1, {P::kSelf}, P::kSelf},
    {"floor", F, 1, {P::kSelf}, P::kSelf},
    {"ceil", F, 1, {P::kSelf}, P::kSelf},
    {"trunc", F, 1, {P::kSelf}, P::kSelf},
    {"rint", F, 1, {P::kSelf}, P::kSelf},
    {"fma", F, 3, {P::kSelf, P::kSelf, P::kSelf}, P::kSelf},
    {"cmpeq", F, 2, {P::kSelf, P::kSelf}, P::kOther},
    {"cmpne", F, 2, {P::kSelf, P::kSelf}, P::kOther},
    {"cmplt", F, 2, {P::kSelf, P::kSelf}, P::kOther},
    {"cmple", F, 2, {P::kSelf, P::kSelf}, P::kOther},
    {"cmpgt", F, 2, {P::kSelf, P::kSelf}, P::kOther},
    {"cmpge", F, 2, {P::kSelf, P::kSelf}, P::kOther},
    {"bits", F, 1, {P::kSelf}, P::kOther},
    {"cvtt", F, 1, {P::kSelf}, P::kOther},
    {"sum", F, 1, {P::kSelf}, P::kDouble},
    {"minlane", F, 1, {P::kSelf}, P::kDouble},
    {"maxlane", F, 1, {P::kSelf}, P::kDouble},
    {"make", I, -1, {}, P::kSelf},
    {"splat", I, 1, {P::kInt}, P::kSelf},
    {"zero", I, 0, {}, P::kSelf},
    {"load", I, 2, {P::kI64List, P::kInt}, P::kSelf},
    {"store", I, 3, {P::kSelf, P::kI64List, P::kInt}, P::kVoid},
    {"lane", I, 2, {P::kSelf, P::kConstInt}, P::kInt},
    {"add", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"sub", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"mul", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"and", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"or", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"xor", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"not", I, 1, {P::kSelf}, P::kSelf},
    {"neg", I, 1, {P::kSelf}, P::kSelf},
    {"shl", I, 2, {P::kSelf, P::kConstInt}, P::kSelf},
    {"sar", I, 2, {P::kSelf, P::kConstInt}, P::kSelf},
    {"shr", I, 2, {P::kSelf, P::kConstInt}, P::kSelf},
    {"cmpeq", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"cmpgt", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"cmplt", I, 2, {P::kSelf, P::kSelf}, P::kSelf},
    {"sel", I, 3, {P::kSelf, P::kOther, P::kOther}, P::kOther},
    {"seli", I, 3, {P::kSelf, P::kSelf, P::kSelf}, P::kSelf},
    {"cvt", I, 1, {P::kSelf}, P::kOther},
    {"bitsf", I, 1, {P::kSelf}, P::kOther},
    {"sum", I, 1, {P::kSelf}, P::kInt},
};
#undef F
#undef I

const Sig* LookupSig(Lane lane, const char* op) {
  for (const Sig& s : kSigs) {
    if (s.lane == lane && strcmp(s.op, op) == 0) return &s;
  }
  return nullptr;
}

// The other lane kind's class with the same lane count (Int64x8 for
// Float64x8 ...), found in raya:typed_data by its layout.
bool OtherClass(Zone* zone, const VecClass& self, VecClass* out) {
  if (self.core) {
    // Float64x2's companion: Int64x2, in raya:typed_data.
    const Library& lib = Library::Handle(zone, Library::TypedDataLibrary());
    Class& cls = Class::Handle(zone);
    ClassDictionaryIterator it(lib, ClassDictionaryIterator::kIteratePrivate);
    while (it.HasNext()) {
      cls = it.GetNextClass();
      VecClass v;
      if (ClassLayout(zone, cls, &v) && v.lane == Lane::kInt && v.lanes == 2) {
        *out = v;
        return true;
      }
    }
    return false;
  }
  if (self.lane == Lane::kInt && self.lanes == 2) {
    // Float64x2: the VM's class.
    out->lane = Lane::kFloat;
    out->lanes = 2;
    out->core = true;
    out->offset = 0;
    out->cls = nullptr;
    return true;
  }
  // In the class's own library first, then raya:typed_data.
  Class& cls = Class::Handle(zone);
  const Lane want = self.lane == Lane::kFloat ? Lane::kInt : Lane::kFloat;
  Library& lib = Library::Handle(zone, self.cls->library());
  for (intptr_t pass = 0; pass < 2; pass++) {
    if (pass == 1) lib = Library::TypedDataLibrary();
    ClassDictionaryIterator it(lib, ClassDictionaryIterator::kIteratePrivate);
    while (it.HasNext()) {
      cls = it.GetNextClass();
      VecClass v;
      if (ClassLayout(zone, cls, &v) && v.lane == want &&
          v.lanes == self.lanes) {
        *out = v;
        return true;
      }
    }
  }
  return false;
}

bool ParamMatches(Zone* zone,
                  const AbstractType& type,
                  P p,
                  const VecClass& self,
                  const VecClass& other) {
  if (p == P::kVoid) return true;  // a void result: anything
  if (type.IsNull() || type.IsNullable()) return false;
  VecClass v;
  switch (p) {
    case P::kSelf:
      return TypeLayout(zone, type, &v) && v.lane == self.lane &&
             v.lanes == self.lanes;
    case P::kOther:
      return TypeLayout(zone, type, &v) && v.lane == other.lane &&
             v.lanes == other.lanes;
    case P::kDouble:
      return type.IsDoubleType();
    case P::kInt:
    case P::kConstInt:
      return type.IsIntType();
    case P::kF64List:
    case P::kI64List: {
      if (!type.IsType()) return false;
      const Class& cls = Class::Handle(zone, type.type_class());
      const char* want = p == P::kF64List ? "Float64List" : "Int64List";
      return cls.library() == Library::TypedDataLibrary() &&
             strcmp(String::Handle(zone, cls.Name()).ToCString(), want) == 0;
    }
    case P::kVoid:
      return true;  // the result isn't used
  }
  return false;
}

// ---------------------------------------------------------------------------
// Building the replacement.

class Builder : public ValueObject {
 public:
  Builder(FlowGraph* flow_graph, StaticCallInstr* call, intptr_t width)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        call_(call),
        width_(width) {}

  // The pieces of a vector argument.
  void Pieces(Definition* arg,
              const VecClass& v,
              GrowableArray<Definition*>* out) {
    out->Clear();
    if (v.core) {
      out->Add(arg);  // unboxed by SelectRepresentations
      return;
    }
    const intptr_t k = (8 * v.lanes) / width_;
    for (intptr_t j = 0; j < k; j++) {
      out->Add(Emit(new (zone_) RayaVecUnboxInstr(new (zone_) Value(arg), j,
                                                   width_,
                                                   v.offset + j * width_)));
    }
  }

  Definition* Box(const GrowableArray<Definition*>& pieces,
                  const VecClass& v) {
    if (v.core) {
      ASSERT(pieces.length() == 1);
      return pieces[0];
    }
    InputsArray inputs(zone_, pieces.length());
    for (Definition* p : pieces) inputs.Add(new (zone_) Value(p));
    return Emit(new (zone_) RayaVecBoxInstr(std::move(inputs), *v.cls, width_,
                                            v.offset));
  }

  Definition* Op(RayaVecOpInstr::Op op,
                 std::initializer_list<Definition*> args,
                 int64_t imm = 0,
                 intptr_t width = -1) {
    InputsArray inputs(zone_, args.size());
    for (Definition* a : args) inputs.Add(new (zone_) Value(a));
    return Emit(new (zone_) RayaVecOpInstr(std::move(inputs), op,
                                           width < 0 ? width_ : width, imm));
  }

  Definition* OpN(RayaVecOpInstr::Op op, const GrowableArray<Definition*>& args) {
    InputsArray inputs(zone_, args.length());
    for (Definition* a : args) inputs.Add(new (zone_) Value(a));
    return Emit(new (zone_) RayaVecOpInstr(std::move(inputs), op, width_, 0));
  }

  Definition* Emit(Definition* def) {
    flow_graph_->InsertBefore(call_, def, nullptr, FlowGraph::kValue);
    last_ = def;
    return def;
  }

  // A definition that can throw: it gets the call's environment.
  Definition* EmitChecked(Definition* def) {
    flow_graph_->InsertBefore(call_, def, call_->env(), FlowGraph::kValue);
    last_ = def;
    return def;
  }

  void EmitEffect(Instruction* instr) {
    flow_graph_->InsertBefore(call_, instr, nullptr, FlowGraph::kEffect);
  }

  // index .. index + n - 1 are indices of `list`; returns the checked index.
  // (@pragma('vm:unsafe:no-bounds-checks') on the function: no check.)
  Definition* CheckRange(Definition* list, Definition* index, intptr_t n) {
    if (flow_graph_->ShouldOmitCheckBoundsIn(call_->env() != nullptr
                                                 ? call_->env()->function()
                                                 : flow_graph_->function())) {
      return index;
    }
    return EmitChecked(new (zone_) RayaVecCheckInstr(
        new (zone_) Value(index), new (zone_) Value(list), n,
        call_->deopt_id(), call_->source()));
  }

  Zone* zone() const { return zone_; }
  StaticCallInstr* call() const { return call_; }
  intptr_t width() const { return width_; }
  FlowGraph* flow_graph() const { return flow_graph_; }

 private:
  FlowGraph* flow_graph_;
  Zone* zone_;
  StaticCallInstr* call_;
  intptr_t width_;
  Definition* last_ = nullptr;
};

// The ops a replacement will emit, so it is all or nothing.
bool OpsSupported(std::initializer_list<RayaVecOpInstr::Op> ops,
                  intptr_t width) {
  for (auto op : ops) {
    if (!RayaVec::Supported(op, width)) return false;
  }
  return true;
}

using Op = RayaVecOpInstr::Op;

bool Elementwise(const char* name, Lane lane, Op* op, bool* swap) {
  *swap = false;
  struct E {
    const char* name;
    Lane lane;
    Op op;
    bool swap;
  };
  static const E kE[] = {
      {"add", Lane::kFloat, RayaVecOpInstr::kFAdd, false},
      {"sub", Lane::kFloat, RayaVecOpInstr::kFSub, false},
      {"mul", Lane::kFloat, RayaVecOpInstr::kFMul, false},
      {"div", Lane::kFloat, RayaVecOpInstr::kFDiv, false},
      {"min", Lane::kFloat, RayaVecOpInstr::kFMin, false},
      {"max", Lane::kFloat, RayaVecOpInstr::kFMax, false},
      {"neg", Lane::kFloat, RayaVecOpInstr::kFNeg, false},
      {"abs", Lane::kFloat, RayaVecOpInstr::kFAbs, false},
      {"sqrt", Lane::kFloat, RayaVecOpInstr::kFSqrt, false},
      {"floor", Lane::kFloat, RayaVecOpInstr::kFFloor, false},
      {"ceil", Lane::kFloat, RayaVecOpInstr::kFCeil, false},
      {"trunc", Lane::kFloat, RayaVecOpInstr::kFTrunc, false},
      {"rint", Lane::kFloat, RayaVecOpInstr::kFRint, false},
      {"fma", Lane::kFloat, RayaVecOpInstr::kFFma, false},
      {"cmpeq", Lane::kFloat, RayaVecOpInstr::kFCmpEq, false},
      {"cmpne", Lane::kFloat, RayaVecOpInstr::kFCmpNe, false},
      {"cmplt", Lane::kFloat, RayaVecOpInstr::kFCmpLt, false},
      {"cmple", Lane::kFloat, RayaVecOpInstr::kFCmpLe, false},
      {"cmpgt", Lane::kFloat, RayaVecOpInstr::kFCmpLt, true},
      {"cmpge", Lane::kFloat, RayaVecOpInstr::kFCmpLe, true},
      {"cvtt", Lane::kFloat, RayaVecOpInstr::kFToInt, false},
      {"add", Lane::kInt, RayaVecOpInstr::kIAdd, false},
      {"sub", Lane::kInt, RayaVecOpInstr::kISub, false},
      {"mul", Lane::kInt, RayaVecOpInstr::kIMul, false},
      {"and", Lane::kInt, RayaVecOpInstr::kIAnd, false},
      {"or", Lane::kInt, RayaVecOpInstr::kIOr, false},
      {"xor", Lane::kInt, RayaVecOpInstr::kIXor, false},
      {"not", Lane::kInt, RayaVecOpInstr::kINot, false},
      {"neg", Lane::kInt, RayaVecOpInstr::kINeg, false},
      {"cmpeq", Lane::kInt, RayaVecOpInstr::kICmpEq, false},
      {"cmpgt", Lane::kInt, RayaVecOpInstr::kICmpGt, false},
      {"cmplt", Lane::kInt, RayaVecOpInstr::kICmpGt, true},
      {"sel", Lane::kInt, RayaVecOpInstr::kSelect, false},
      {"seli", Lane::kInt, RayaVecOpInstr::kSelect, false},
      {"cvt", Lane::kInt, RayaVecOpInstr::kIToFloat, false},
  };
  for (const E& e : kE) {
    if (e.lane == lane && strcmp(e.name, name) == 0) {
      *op = e.op;
      *swap = e.swap;
      return true;
    }
  }
  return false;
}

bool ConstInt(Definition* def, int64_t* out) {
  def = def->OriginalDefinition();
  if (!def->IsConstant()) return false;
  const Object& v = def->AsConstant()->value();
  if (!v.IsInteger()) return false;
  *out = Integer::Cast(v).Value();
  return true;
}

// Raya (SP-040): math.fma.
bool TryReplaceFma(FlowGraph* flow_graph,
                   ForwardInstructionIterator* iterator,
                   StaticCallInstr* call,
                   const Function& function) {
  if (function.NumParameters() != 3 || call->ArgumentCount() != 3) {
    return false;
  }
  Zone* zone = flow_graph->zone();
  AbstractType& type = AbstractType::Handle(zone);
  for (intptr_t i = 0; i < 3; i++) {
    type = function.ParameterTypeAt(i);
    if (type.IsNullable() || !type.IsDoubleType()) return false;
  }
  type = function.result_type();
  if (type.IsNullable() || !type.IsDoubleType()) return false;
  if (!RayaVec::Supported(RayaVecOpInstr::kScalarFma, 8)) {
    TRACE("RayaVec: %s: no fused multiply-add on this target (its Raya body "
          "runs)\n",
          function.ToCString());
    return false;
  }
  InputsArray inputs(zone, 3);
  for (intptr_t i = 0; i < 3; i++) {
    inputs.Add(new (zone) Value(call->ArgumentAt(i)));
  }
  auto* op = new (zone) RayaVecOpInstr(std::move(inputs),
                                       RayaVecOpInstr::kScalarFma, 8, 0);
  TRACE("RayaVec: %s -> fma.f64\n", function.ToCString());
  call->ReplaceWith(op, iterator);
  return true;
}

}  // namespace

#endif  // defined(TARGET_ARCH_X64) || defined(TARGET_ARCH_ARM64)

bool RayaVec::TryReplaceStaticCall(FlowGraph* flow_graph,
                                   ForwardInstructionIterator* iterator,
                                   StaticCallInstr* call) {
#if defined(TARGET_ARCH_X64) || defined(TARGET_ARCH_ARM64)
  if (!FLAG_raya_vec || !CompilerState::Current().is_aot() ||
      !FlowGraphCompiler::SupportsUnboxedSimd128()) {
    return false;
  }
  const Function& function = call->function();
  if (!function.has_pragma() || function.IsGeneric() ||
      function.HasOptionalParameters() || call->type_args_len() != 0) {
    return false;
  }
  Thread* thread = Thread::Current();
  Zone* zone = flow_graph->zone();
  Object& options = Object::Handle(zone);
  const String& intrinsic =
      String::Handle(zone, Symbols::New(thread, "raya:intrinsic"));
  if (Library::FindPragma(thread, /*only_core=*/false, function, intrinsic,
                          /*multiple=*/false, &options) &&
      options.IsString()) {
    if (strcmp(String::Cast(options).ToCString(), "fma.f64") == 0) {
      return TryReplaceFma(flow_graph, iterator, call, function);
    }
    return false;
  }
  const String& simd = String::Handle(zone, Symbols::New(thread, "raya:simd"));
  if (!Library::FindPragma(thread, /*only_core=*/false, function, simd,
                           /*multiple=*/false, &options) ||
      !options.IsString()) {
    return false;
  }
  const char* name = String::Cast(options).ToCString();
  // "<f64x | i64x><lanes>.<op>".
  Lane lane;
  if (strncmp(name, "f64x", 4) == 0) {
    lane = Lane::kFloat;
  } else if (strncmp(name, "i64x", 4) == 0) {
    lane = Lane::kInt;
  } else {
    return false;
  }
  const intptr_t lanes = name[4] - '0';
  if ((lanes != 2 && lanes != 4 && lanes != 8) || name[5] != '.') return false;
  const char* opname = name + 6;
  const Sig* sig = LookupSig(lane, opname);
  if (sig == nullptr) return false;

  // The arguments: a factory may have its type arguments first.
  const intptr_t nparams = sig->nparams < 0 ? lanes : sig->nparams;
  const intptr_t first =
      function.IsFactory() && function.NumParameters() == nparams + 1 ? 1 : 0;
  if (function.NumParameters() != first + nparams ||
      call->ArgumentCount() != first + nparams) {
    TRACE("RayaVec: %s: '%s' doesn't take %" Pd " arguments\n",
          function.ToCString(), name, nparams);
    return false;
  }

  // The op's own type: the class of a kSelf parameter or result.
  VecClass self, other;
  AbstractType& type = AbstractType::Handle(zone);
  type = sig->result == P::kSelf ? function.result_type()
         : sig->nparams > 0 && sig->params[0] == P::kSelf
             ? function.ParameterTypeAt(first)
             : AbstractType::null();
  if (sig->result != P::kSelf && !(sig->nparams > 0 &&
                                   sig->params[0] == P::kSelf)) {
    UNREACHABLE();  // every op names its own type first or returns it
  }
  if (!TypeLayout(zone, type, &self) || self.lane != lane ||
      self.lanes != lanes) {
    TRACE("RayaVec: %s: '%s' is not on a %" Pd "-lane vector class\n",
          function.ToCString(), name, lanes);
    return false;
  }
  // The other lane kind's class, only for the ops that take or return it (a
  // program that never uses Int64x8 has none: TFA shook it).
  bool needs_other = sig->result == P::kOther;
  for (intptr_t i = 0; i < sig->nparams; i++) {
    needs_other = needs_other || sig->params[i] == P::kOther;
  }
  if (needs_other && !OtherClass(zone, self, &other)) {
    TRACE("RayaVec: %s: '%s' has no %s class with %" Pd " lanes\n",
          function.ToCString(), name,
          lane == Lane::kFloat ? "Int64" : "Float64", lanes);
    return false;
  }
  for (intptr_t i = 0; i < nparams; i++) {
    type = function.ParameterTypeAt(first + i);
    const P p = sig->nparams < 0 ? (lane == Lane::kFloat ? P::kDouble : P::kInt)
                                 : sig->params[i];
    if (!ParamMatches(zone, type, p, self, other)) {
      TRACE("RayaVec: %s: parameter %" Pd " doesn't match '%s'\n",
            function.ToCString(), i, name);
      return false;
    }
  }
  type = function.result_type();
  if (!ParamMatches(zone, type, sig->result, self, other)) {
    TRACE("RayaVec: %s: result doesn't match '%s'\n", function.ToCString(),
          name);
    return false;
  }

  // The registers: as wide as the target has, up to the whole vector.
  const intptr_t bytes = 8 * lanes;
  const intptr_t width = bytes < MaxWidth() ? bytes : MaxWidth();
  const intptr_t k = bytes / width;
  const intptr_t per = width / 8;  // lanes per register
  auto arg = [&](intptr_t i) { return call->ArgumentAt(first + i); };
  Builder b(flow_graph, call, width);
  GrowableArray<Definition*> x, y, z, out;
  const VecClass& result_class =
      sig->result == P::kSelf ? self : other;  // for vector results

  // Check support before emitting anything.
  Op eop;
  bool swap = false;
  const bool elementwise = Elementwise(opname, lane, &eop, &swap);
  bool ok = true;
  if (elementwise) {
    ok = OpsSupported({eop}, width);
  } else if (strcmp(opname, "make") == 0) {
    ok = OpsSupported({lane == Lane::kFloat ? RayaVecOpInstr::kFMake
                                            : RayaVecOpInstr::kIMake},
                      width);
  } else if (strcmp(opname, "splat") == 0) {
    ok = OpsSupported({lane == Lane::kFloat ? RayaVecOpInstr::kFSplat
                                            : RayaVecOpInstr::kISplat,
                       RayaVecOpInstr::kSplatConst},
                      width);
  } else if (strcmp(opname, "zero") == 0) {
    ok = OpsSupported({RayaVecOpInstr::kZero}, width);
  } else if (strcmp(opname, "lane") == 0) {
    ok = OpsSupported({lane == Lane::kFloat ? RayaVecOpInstr::kFLane
                                            : RayaVecOpInstr::kILane},
                      width);
  } else if (strcmp(opname, "sum") == 0) {
    ok = lane == Lane::kFloat
             ? OpsSupported({RayaVecOpInstr::kFAdd, RayaVecOpInstr::kFSum},
                            width)
             : OpsSupported({RayaVecOpInstr::kIAdd, RayaVecOpInstr::kISum},
                            width);
  } else if (strcmp(opname, "minlane") == 0) {
    ok = OpsSupported({RayaVecOpInstr::kFMin, RayaVecOpInstr::kFMinLane},
                      width);
  } else if (strcmp(opname, "maxlane") == 0) {
    ok = OpsSupported({RayaVecOpInstr::kFMax, RayaVecOpInstr::kFMaxLane},
                      width);
  } else if (strcmp(opname, "shl") == 0 || strcmp(opname, "sar") == 0 ||
             strcmp(opname, "shr") == 0) {
    const Op op = opname[1] == 'h' && opname[2] == 'l' ? RayaVecOpInstr::kIShl
                  : opname[1] == 'a'                   ? RayaVecOpInstr::kISar
                                                       : RayaVecOpInstr::kIShr;
    int64_t n = 0;
    ok = OpsSupported({op}, width) && ConstInt(arg(1), &n) && n >= 0 && n < 64;
  } else if (strcmp(opname, "gather") == 0) {
    ok = GatherSupported(width);
  } else if (strcmp(opname, "load") == 0 || strcmp(opname, "store") == 0 ||
             strcmp(opname, "bits") == 0 || strcmp(opname, "bitsf") == 0) {
    ok = true;
  } else {
    ok = false;
  }
  if (!ok) {
    TRACE("RayaVec: %s: '%s' is not available for this target (its Raya body "
          "runs)\n",
          function.ToCString(), name);
    return false;
  }
  CompilerState::Current().raya_note_fpu_width(width);

  Definition* result = nullptr;
  if (elementwise) {
    const intptr_t n = eop == RayaVecOpInstr::kFFma ||
                               eop == RayaVecOpInstr::kSelect
                           ? 3
                       : (strcmp(opname, "neg") == 0 ||
                          strcmp(opname, "abs") == 0 ||
                          strcmp(opname, "sqrt") == 0 ||
                          strcmp(opname, "floor") == 0 ||
                          strcmp(opname, "ceil") == 0 ||
                          strcmp(opname, "trunc") == 0 ||
                          strcmp(opname, "rint") == 0 ||
                          strcmp(opname, "not") == 0 ||
                          strcmp(opname, "cvtt") == 0 ||
                          strcmp(opname, "cvt") == 0)
                           ? 1
                           : 2;
    // Operand classes: sel's 2nd and 3rd are the float class.
    const bool sel = strcmp(opname, "sel") == 0;
    b.Pieces(arg(0), self, &x);
    if (n >= 2) b.Pieces(arg(1), sel ? other : self, &y);
    if (n == 3) b.Pieces(arg(2), sel ? other : self, &z);
    for (intptr_t j = 0; j < k; j++) {
      switch (n) {
        case 1:
          out.Add(b.Op(eop, {x[j]}));
          break;
        case 2:
          out.Add(swap ? b.Op(eop, {y[j], x[j]}) : b.Op(eop, {x[j], y[j]}));
          break;
        default:
          // fma: (c, a, b), the accumulator first; select: (f, t, mask),
          // the false lanes first (BIT / VPTERNLOGQ write them in place).
          if (eop == RayaVecOpInstr::kFFma) {
            out.Add(b.Op(eop, {z[j], x[j], y[j]}));
          } else {
            out.Add(b.Op(eop, {z[j], y[j], x[j]}));
          }
          break;
      }
    }
    result = b.Box(out, result_class);
  } else if (strcmp(opname, "make") == 0) {
    GrowableArray<Definition*> scalars;
    for (intptr_t j = 0; j < k; j++) {
      scalars.Clear();
      for (intptr_t l = 0; l < per; l++) scalars.Add(arg(j * per + l));
      out.Add(b.OpN(lane == Lane::kFloat ? RayaVecOpInstr::kFMake
                                         : RayaVecOpInstr::kIMake,
                    scalars));
    }
    result = b.Box(out, self);
  } else if (strcmp(opname, "splat") == 0 || strcmp(opname, "zero") == 0) {
    // A constant is splatted from memory (no scalar register: on x64 a
    // scalar double load is an SSE instruction, slow among YMM / ZMM code).
    Definition* c = opname[0] == 's' ? arg(0)->OriginalDefinition() : nullptr;
    int64_t bits = 0;
    bool constant = false;
    if (c != nullptr && c->IsConstant()) {
      const Object& v = c->AsConstant()->value();
      if (v.IsDouble()) {
        bits = bit_cast<int64_t>(Double::Cast(v).value());
        constant = true;
      } else if (v.IsInteger()) {
        bits = Integer::Cast(v).Value();
        constant = true;
      }
    }
    Definition* v =
        opname[0] == 'z' ? b.Op(RayaVecOpInstr::kZero, {})
        : constant       ? b.Op(RayaVecOpInstr::kSplatConst, {}, bits)
                         : b.Op(lane == Lane::kFloat ? RayaVecOpInstr::kFSplat
                                                     : RayaVecOpInstr::kISplat,
                                {arg(0)});
    for (intptr_t j = 0; j < k; j++) out.Add(v);
    result = b.Box(out, self);
  } else if (strcmp(opname, "lane") == 0) {
    int64_t l = 0;
    if (!ConstInt(arg(1), &l) || l < 0 || l >= lanes) {
      // A lane that isn't a constant in range: the body checks and throws.
      return false;
    }
    b.Pieces(arg(0), self, &x);
    result = b.Op(lane == Lane::kFloat ? RayaVecOpInstr::kFLane
                                       : RayaVecOpInstr::kILane,
                  {x[l / per]}, l % per);
  } else if (strcmp(opname, "sum") == 0 || strcmp(opname, "minlane") == 0 ||
             strcmp(opname, "maxlane") == 0) {
    Op combine, last;
    if (lane == Lane::kInt) {
      combine = RayaVecOpInstr::kIAdd;
      last = RayaVecOpInstr::kISum;
    } else if (opname[0] == 's') {
      combine = RayaVecOpInstr::kFAdd;
      last = RayaVecOpInstr::kFSum;
    } else if (opname[1] == 'i') {
      combine = RayaVecOpInstr::kFMin;
      last = RayaVecOpInstr::kFMinLane;
    } else {
      combine = RayaVecOpInstr::kFMax;
      last = RayaVecOpInstr::kFMaxLane;
    }
    b.Pieces(arg(0), self, &x);
    // The halving tree across registers: register j with register j + k / 2
    // holds lanes l and l + lanes / 2, as the tree pairs them.
    for (intptr_t m = k; m > 1; m /= 2) {
      for (intptr_t j = 0; j < m / 2; j++) {
        x[j] = b.Op(combine, {x[j], x[j + m / 2]});
      }
    }
    result = b.Op(last, {x[0]});
  } else if (strcmp(opname, "shl") == 0 || strcmp(opname, "sar") == 0 ||
             strcmp(opname, "shr") == 0) {
    const Op op = opname[1] == 'h' && opname[2] == 'l' ? RayaVecOpInstr::kIShl
                  : opname[1] == 'a'                   ? RayaVecOpInstr::kISar
                                                       : RayaVecOpInstr::kIShr;
    int64_t n = 0;
    ConstInt(arg(1), &n);
    b.Pieces(arg(0), self, &x);
    for (intptr_t j = 0; j < k; j++) out.Add(b.Op(op, {x[j]}, n));
    result = b.Box(out, self);
  } else if (strcmp(opname, "bits") == 0 || strcmp(opname, "bitsf") == 0) {
    // The same bits, the other class.
    b.Pieces(arg(0), self, &x);
    result = b.Box(x, other);
  } else if (strcmp(opname, "load") == 0) {
    Definition* list = arg(0);
    Definition* index = b.CheckRange(list, arg(1), lanes);
    for (intptr_t j = 0; j < k; j++) {
      out.Add(b.Emit(new (b.zone()) RayaVecLoadInstr(
          new (b.zone()) Value(list), new (b.zone()) Value(index), j * per,
          width)));
    }
    result = b.Box(out, self);
  } else if (strcmp(opname, "store") == 0) {
    b.Pieces(arg(0), self, &x);
    Definition* list = b.EmitChecked(new (b.zone()) CheckWritableInstr(
        new (b.zone()) Value(arg(1)), call->deopt_id(), call->source()));
    Definition* index = b.CheckRange(list, arg(2), lanes);
    for (intptr_t j = 0; j < k; j++) {
      b.EmitEffect(new (b.zone()) RayaVecStoreInstr(
          new (b.zone()) Value(list), new (b.zone()) Value(index),
          new (b.zone()) Value(x[j]), j * per, width));
    }
    result = flow_graph->constant_null();
  } else if (strcmp(opname, "gather") == 0) {
    b.Pieces(arg(1), other, &y);
    for (intptr_t j = 0; j < k; j++) {
      out.Add(b.EmitChecked(new (b.zone()) RayaVecGatherInstr(
          new (b.zone()) Value(arg(0)), new (b.zone()) Value(y[j]),
          new (b.zone()) Value(arg(2)), width, call->deopt_id(),
          call->source())));
    }
    result = b.Box(out, self);
  } else {
    UNREACHABLE();
  }
  TRACE("RayaVec: %s -> %s (%" Pd " x %" Pd " bytes)\n", function.ToCString(),
        name, k, width);
  call->ReplaceUsesWith(result);
  iterator->RemoveCurrentFromGraph();
  return true;
#else
  return false;
#endif
}

// ---------------------------------------------------------------------------
// Negations and constants.

namespace {

// x if def is FNeg(x).
Definition* Negated(Definition* def) {
  auto* op = def->AsRayaVecOp();
  if (op == nullptr || op->op() != RayaVecOpInstr::kFNeg || op->cpos() >= 0) {
    return nullptr;
  }
  return op->InputAt(0)->definition();
}

RayaVecOpInstr* NewOp(Zone* zone,
                      RayaVecOpInstr::Op op,
                      std::initializer_list<Definition*> in,
                      intptr_t width,
                      int64_t imm = 0,
                      intptr_t cpos = -1) {
  InputsArray inputs(zone, in.size());
  for (Definition* d : in) inputs.Add(new (zone) Value(d));
  return new (zone) RayaVecOpInstr(std::move(inputs), op, width, imm, cpos);
}

// The same lanes without a separate negation, or nullptr. IEEE 754: x - y is
// x + (-y); -(a * b) is RN(-(ab)) = -RN(ab) (round to nearest is symmetric),
// so a negated operand of a product, or of a fused product, moves into the
// op exactly.
RayaVecOpInstr* FoldNegation(Zone* zone, RayaVecOpInstr* op) {
  if (op->cpos() >= 0) return nullptr;
  using O = RayaVecOpInstr;
  const intptr_t w = op->width();
  auto in = [&](intptr_t i) { return op->InputAt(i)->definition(); };
  switch (op->op()) {
    case O::kFAdd:
      if (Definition* b = Negated(in(1))) return NewOp(zone, O::kFSub, {in(0), b}, w);
      if (Definition* a = Negated(in(0))) return NewOp(zone, O::kFSub, {in(1), a}, w);
      return nullptr;
    case O::kFSub:
      if (Definition* b = Negated(in(1))) return NewOp(zone, O::kFAdd, {in(0), b}, w);
      return nullptr;
    case O::kFMul: {
      Definition* a = Negated(in(0));
      Definition* b = Negated(in(1));
      if (a != nullptr && b != nullptr) return NewOp(zone, O::kFMul, {a, b}, w);
      return nullptr;
    }
    case O::kFFma:
    case O::kFNmadd:
    case O::kFMsub:
    case O::kFNmsub: {
      // Signs: product (neg_p) and addend (neg_c). Inputs (c, a, b).
      bool neg_p = op->op() == O::kFNmadd || op->op() == O::kFNmsub;
      bool neg_c = op->op() == O::kFMsub || op->op() == O::kFNmsub;
      Definition* c = in(0);
      Definition* a = in(1);
      Definition* b = in(2);
      bool changed = false;
      if (Definition* x = Negated(a)) {
        a = x;
        neg_p = !neg_p;
        changed = true;
      }
      if (Definition* x = Negated(b)) {
        b = x;
        neg_p = !neg_p;
        changed = true;
      }
      if (Definition* x = Negated(c)) {
        c = x;
        neg_c = !neg_c;
        changed = true;
      }
      if (!changed) return nullptr;
      const O::Op kind = neg_p ? (neg_c ? O::kFNmsub : O::kFNmadd)
                               : (neg_c ? O::kFMsub : O::kFFma);
      if (!RayaVec::Supported(kind, w)) return nullptr;
      return NewOp(zone, kind, {c, a, b}, w);
    }
    default:
      return nullptr;
  }
}

// The constant operand's bits, if input i is a SplatConst.
bool SplatBits(Definition* def, int64_t* bits) {
  auto* op = def->AsRayaVecOp();
  if (op == nullptr || op->op() != RayaVecOpInstr::kSplatConst) return false;
  *bits = op->imm();
  return true;
}

bool Commutes(RayaVecOpInstr::Op op) {
  using O = RayaVecOpInstr;
  switch (op) {
    case O::kFAdd:
    case O::kFMul:
    case O::kIAdd:
    case O::kIAnd:
    case O::kIOr:
    case O::kIXor:
    case O::kFCmpEq:
    case O::kFCmpNe:
    case O::kICmpEq:
      return true;
    default:
      return false;
  }
}

// The op with one SplatConst operand taken from memory, or nullptr.
RayaVecOpInstr* FoldConstant(Zone* zone, RayaVecOpInstr* op) {
  using O = RayaVecOpInstr;
  if (op->cpos() >= 0) return nullptr;
  const intptr_t n = op->InputCount();
  const bool fused = op->op() == O::kFFma || op->op() == O::kFNmadd ||
                     op->op() == O::kFMsub || op->op() == O::kFNmsub;
  if (n != 2 && !fused) return nullptr;
  for (intptr_t i = n - 1; i >= 0; i--) {
    int64_t bits;
    if (!SplatBits(op->InputAt(i)->definition(), &bits)) continue;
    intptr_t pos = i;
    GrowableArray<Definition*> rest;
    for (intptr_t j = 0; j < n; j++) {
      if (j != i) rest.Add(op->InputAt(j)->definition());
    }
    // A commutative binary op takes its constant second.
    if (n == 2 && pos == 0 && Commutes(op->op())) pos = 1;
    // c + a * b, inputs (c, a, b): either factor can be the constant one (2).
    if (fused && pos == 1) pos = 2;
    if (!RayaVec::ConstOperandSupported(op->op(), pos, op->width())) continue;
    InputsArray inputs(zone, rest.length());
    for (Definition* d : rest) inputs.Add(new (zone) Value(d));
    return new (zone) RayaVecOpInstr(std::move(inputs), op->op(), op->width(),
                                     bits, pos);
  }
  return nullptr;
}

}  // namespace

#if !defined(TARGET_ARCH_X64) && !defined(TARGET_ARCH_ARM64)
// No vector code on the other targets: every op's Raya body runs.
intptr_t RayaVec::MaxWidth() {
  return 0;
}
intptr_t RayaVec::ExtraFpuRegisters() {
  return 0;
}
bool RayaVec::Supported(RayaVecOpInstr::Op op, intptr_t width) {
  return false;
}
bool RayaVec::GatherSupported(intptr_t width) {
  return false;
}
bool RayaVec::ConstOperandSupported(RayaVecOpInstr::Op op,
                                    intptr_t pos,
                                    intptr_t width) {
  return false;
}
#endif

bool RayaVec::Optimize(FlowGraph* flow_graph) {
  bool changed = UnboxPhis(flow_graph);
  if (!CompilerState::Current().is_aot()) return changed;
  Zone* zone = flow_graph->zone();
  for (intptr_t round = 0; round < 2; round++) {
    for (BlockIterator b = flow_graph->reverse_postorder_iterator(); !b.Done();
         b.Advance()) {
      for (ForwardInstructionIterator it(b.Current()); !it.Done();
           it.Advance()) {
        auto* op = it.Current()->AsRayaVecOp();
        if (op == nullptr) continue;
        RayaVecOpInstr* folded =
            round == 0 ? FoldNegation(zone, op) : FoldConstant(zone, op);
        if (folded != nullptr) {
          op->ReplaceWith(folded, &it);
          changed = true;
        }
      }
    }
  }
  return changed;
}

// ---------------------------------------------------------------------------
// Phis of boxes.

bool RayaVec::UnboxPhis(FlowGraph* flow_graph) {
  Zone* zone = flow_graph->zone();
  // Candidates: phis every input of which is a box of one layout or another
  // candidate. Shrink to a fixed point.
  struct Cand : public ZoneObject {
    PhiInstr* phi;
    intptr_t width;
    intptr_t count;
    intptr_t offset;
    const Class* cls;
    GrowableArray<PhiInstr*> pieces;
  };
  GrowableArray<Cand*> cands;
  // Candidates by SSA index.
  GrowableArray<Cand*> by_index(zone, flow_graph->current_ssa_temp_index());
  by_index.EnsureLength(flow_graph->current_ssa_temp_index(), nullptr);
  auto lookup = [&](PhiInstr* phi) -> Cand* {
    if (!phi->HasSSATemp() || phi->ssa_temp_index() >= by_index.length()) {
      return nullptr;
    }
    return by_index[phi->ssa_temp_index()];
  };
  for (BlockIterator bi = flow_graph->reverse_postorder_iterator(); !bi.Done();
       bi.Advance()) {
    JoinEntryInstr* join = bi.Current()->AsJoinEntry();
    if (join == nullptr || join->phis() == nullptr) continue;
    for (PhiIterator it(join); !it.Done(); it.Advance()) {
      PhiInstr* phi = it.Current();
      if (phi->representation() != kTagged) continue;
      RayaVecBoxInstr* some = nullptr;
      for (intptr_t i = 0; i < phi->InputCount(); i++) {
        some = phi->InputAt(i)->definition()->OriginalDefinition()->AsRayaVecBox();
        if (some != nullptr) break;
      }
      if (some == nullptr) continue;
      auto* c = new (zone) Cand();
      c->phi = phi;
      c->width = some->width();
      c->count = some->InputCount();
      c->offset = some->offset();
      c->cls = &some->cls();
      cands.Add(c);
      if (phi->HasSSATemp()) by_index[phi->ssa_temp_index()] = c;
    }
  }
  if (cands.is_empty()) return false;
  bool changed = true;
  while (changed) {
    changed = false;
    for (intptr_t i = 0; i < cands.length(); i++) {
      Cand* c = cands[i];
      if (c == nullptr) continue;
      bool ok = true;
      for (intptr_t j = 0; j < c->phi->InputCount() && ok; j++) {
        Definition* in = c->phi->InputAt(j)->definition()->OriginalDefinition();
        if (auto* box = in->AsRayaVecBox()) {
          ok = box->width() == c->width && box->InputCount() == c->count &&
               box->offset() == c->offset;
        } else if (auto* phi = in->AsPhi()) {
          Cand* d = lookup(phi);
          ok = d != nullptr && d->width == c->width && d->count == c->count &&
               d->offset == c->offset;
        } else {
          ok = false;
        }
      }
      if (!ok) {
        if (c->phi->HasSSATemp()) by_index[c->phi->ssa_temp_index()] = nullptr;
        cands[i] = nullptr;
        changed = true;
      }
    }
  }
  bool any = false;
  // The register phis.
  for (Cand* c : cands) {
    if (c == nullptr) continue;
    JoinEntryInstr* join = c->phi->block();
    for (intptr_t p = 0; p < c->count; p++) {
      auto* phi = new (zone) PhiInstr(join, c->phi->InputCount());
      phi->set_representation(RayaVecOpInstr::VecRep(c->width));
      flow_graph->AllocateSSAIndex(phi);
      phi->mark_alive();
      join->InsertPhi(phi);
      c->pieces.Add(phi);
    }
    any = true;
  }
  if (!any) return false;
  for (Cand* c : cands) {
    if (c == nullptr) continue;
    for (intptr_t j = 0; j < c->phi->InputCount(); j++) {
      Definition* in = c->phi->InputAt(j)->definition()->OriginalDefinition();
      for (intptr_t p = 0; p < c->count; p++) {
        Definition* v;
        if (auto* box = in->AsRayaVecBox()) {
          v = box->InputAt(p)->definition();
        } else {
          v = lookup(in->AsPhi())->pieces[p];
        }
        c->pieces[p]->SetInputAt(j, new (zone) Value(v));
        v->AddInputUse(c->pieces[p]->InputAt(j));
      }
    }
  }
  // Uses: unboxes take the register phis; anything else gets one box, made
  // after the phis.
  for (Cand* c : cands) {
    if (c == nullptr) continue;
    RayaVecBoxInstr* rebox = nullptr;
    for (Value::Iterator it(c->phi->input_use_list()); !it.Done();) {
      Value* use = it.Current();
      it.Advance();
      Instruction* user = use->instruction();
      if (auto* unbox = user->AsRayaVecUnbox()) {
        if (unbox->width() == c->width && unbox->piece() < c->count &&
            c->offset + unbox->piece() * c->width == unbox->offset()) {
          unbox->ReplaceUsesWith(c->pieces[unbox->piece()]);
          continue;
        }
      }
      if (user->IsPhi() && lookup(user->AsPhi()) != nullptr) {
        continue;  // a candidate: it takes the pieces directly
      }
      if (rebox == nullptr) {
        InputsArray inputs(zone, c->count);
        for (PhiInstr* p : c->pieces) inputs.Add(new (zone) Value(p));
        rebox = new (zone) RayaVecBoxInstr(std::move(inputs), *c->cls,
                                           c->width, c->offset);
        flow_graph->AllocateSSAIndex(rebox);
        flow_graph->InsertAfter(c->phi->block(), rebox, nullptr,
                                FlowGraph::kValue);
      }
      use->BindTo(rebox);
    }
    if (c->phi->env_use_list() != nullptr && rebox == nullptr) {
      InputsArray inputs(zone, c->count);
      for (PhiInstr* p : c->pieces) inputs.Add(new (zone) Value(p));
      rebox = new (zone) RayaVecBoxInstr(std::move(inputs), *c->cls, c->width,
                                         c->offset);
      flow_graph->AllocateSSAIndex(rebox);
      flow_graph->InsertAfter(c->phi->block(), rebox, nullptr,
                              FlowGraph::kValue);
    }
    if (rebox != nullptr) c->phi->ReplaceUsesWith(rebox);
  }
  TRACE("RayaVec: register phis in %s\n", flow_graph->function().ToCString());
  return true;
}

}  // namespace dart
