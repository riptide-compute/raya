// Raya (SP-008): native SIMD on arm64. See raya_simd.h.

#include "vm/compiler/backend/raya_simd.h"

#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/loops.h"
#include "vm/compiler/backend/range_analysis.h"
#include "vm/object.h"
#include "vm/symbols.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_simd,
            true,
            "Raya: @pragma('raya:simd') intrinsics and shuffle fusion (arm64).");
DEFINE_FLAG(bool,
            raya_simd_vectorize,
            true,
            "Raya: vectorise element-wise typed-data loops (AOT, arm64).");
DEFINE_FLAG(bool, trace_raya_simd, false, "Raya: trace the RayaSimd pass.");
DEFINE_FLAG(bool,
            raya_simd_dotprod,
            true,
            "Raya: int8 dot-product intrinsics (SDOT/UDOT, FEAT_DotProd: every "
            "Apple arm64 chip from A13 and M1). Off: their Raya bodies run.");
DEFINE_FLAG(bool,
            raya_simd_i8mm,
            false,
            "Raya: int8 matrix multiply-accumulate intrinsics (SMMLA/UMMLA/USMMLA, "
            "FEAT_I8MM: Apple A15 and M2 onwards). Off by default because M1 and "
            "A14 lack it; their Raya bodies run instead.");


#if defined(TARGET_ARCH_ARM64)

#define TRACE(...)                                                             \
  do {                                                                         \
    if (FLAG_trace_raya_simd) THR_Print(__VA_ARGS__);                            \
  } while (false)

namespace {

// ---------------------------------------------------------------------------
// 1. @pragma('raya:simd', '<op>') intrinsics.

enum class Ty : uint8_t { kF32x4, kF64x2, kI32x4, kDouble, kInt, kNone };

struct Intrinsic {
  const char* name;
  SimdOpInstr::Kind kind;
  intptr_t arity;   // Dart parameters, `this` of an extension included.
  Ty params[3];
  Ty result;
  int8_t order[3];  // SimdOp input i <- argument order[i] (-1: none).
  bool shift;       // Argument 1 is a constant shift count (the op's mask).
};

#define F Ty::kF32x4
#define D Ty::kF64x2
#define I Ty::kI32x4
#define R Ty::kDouble
#define N Ty::kInt
#define X Ty::kNone
#define K(Name) SimdOpInstr::k##Name

const Intrinsic kIntrinsics[] = {
    // a.fma(b, c) == a * b + c with one rounding.
    {"f32x4.fma", K(RayaFloat32x4Fma), 3, {F, F, F}, F, {2, 0, 1}, false},
    {"f64x2.fma", K(RayaFloat64x2Fma), 3, {D, D, D}, D, {2, 0, 1}, false},
    {"f32x4.dot", K(RayaFloat32x4Dot), 2, {F, F, X}, R, {0, 1, -1}, false},
    {"f64x2.dot", K(RayaFloat64x2Dot), 2, {D, D, X}, R, {0, 1, -1}, false},
    {"f32x4.sum", K(RayaFloat32x4Sum), 1, {F, X, X}, R, {0, -1, -1}, false},
    {"f64x2.sum", K(RayaFloat64x2Sum), 1, {D, X, X}, R, {0, -1, -1}, false},
    {"f32x4.minLane", K(RayaFloat32x4MinLane), 1, {F, X, X}, R, {0, -1, -1},
     false},
    {"f32x4.maxLane", K(RayaFloat32x4MaxLane), 1, {F, X, X}, R, {0, -1, -1},
     false},
    {"f32x4.floor", K(RayaFloat32x4Floor), 1, {F, X, X}, F, {0, -1, -1}, false},
    {"f32x4.ceil", K(RayaFloat32x4Ceil), 1, {F, X, X}, F, {0, -1, -1}, false},
    {"f32x4.truncate", K(RayaFloat32x4Truncate), 1, {F, X, X}, F, {0, -1, -1},
     false},
    {"f32x4.round", K(RayaFloat32x4Round), 1, {F, X, X}, F, {0, -1, -1}, false},
    {"f64x2.floor", K(RayaFloat64x2Floor), 1, {D, X, X}, D, {0, -1, -1}, false},
    {"f64x2.ceil", K(RayaFloat64x2Ceil), 1, {D, X, X}, D, {0, -1, -1}, false},
    {"f64x2.truncate", K(RayaFloat64x2Truncate), 1, {D, X, X}, D, {0, -1, -1},
     false},
    {"f64x2.round", K(RayaFloat64x2Round), 1, {D, X, X}, D, {0, -1, -1}, false},
    {"f32x4.toInt32x4Truncated", K(RayaFloat32x4ToInt32x4Truncated), 1,
     {F, X, X}, I, {0, -1, -1}, false},
    {"i32x4.toFloat32x4Value", K(RayaInt32x4ToFloat32x4Value), 1, {I, X, X}, F,
     {0, -1, -1}, false},
    {"i32x4.mul", K(RayaInt32x4Mul), 2, {I, I, X}, I, {0, 1, -1}, false},
    {"i32x4.equal", K(RayaInt32x4Equal), 2, {I, I, X}, I, {0, 1, -1}, false},
    {"i32x4.greaterThan", K(RayaInt32x4GreaterThan), 2, {I, I, X}, I,
     {0, 1, -1}, false},
    {"i32x4.shl", K(RayaInt32x4ShiftLeft), 2, {I, N, X}, I, {0, -1, -1}, true},
    {"i32x4.sar", K(RayaInt32x4ShiftRightArithmetic), 2, {I, N, X}, I,
     {0, -1, -1}, true},
    {"i32x4.shr", K(RayaInt32x4ShiftRightLogical), 2, {I, N, X}, I, {0, -1, -1},
     true},
    {"f64x2.equal", K(RayaFloat64x2Equal), 2, {D, D, X}, I, {0, 1, -1}, false},
    {"f64x2.notEqual", K(RayaFloat64x2NotEqual), 2, {D, D, X}, I, {0, 1, -1},
     false},
    {"f64x2.greaterThan", K(RayaFloat64x2GreaterThan), 2, {D, D, X}, I,
     {0, 1, -1}, false},
    {"f64x2.greaterThanOrEqual", K(RayaFloat64x2GreaterThanOrEqual), 2,
     {D, D, X}, I, {0, 1, -1}, false},
    {"f64x2.lessThan", K(RayaFloat64x2LessThan), 2, {D, D, X}, I, {0, 1, -1},
     false},
    {"f64x2.lessThanOrEqual", K(RayaFloat64x2LessThanOrEqual), 2, {D, D, X}, I,
     {0, 1, -1}, false},
    // mask.selectF64(t, f): lanes of t where the 64-bit mask lane is set.
    {"i32x4.selectF64", K(RayaFloat64x2Select), 3, {I, D, D}, D, {0, 1, 2},
     false},
    // Raya (SP-018). Each Int32x4 is 16 int8 (or uint8) lanes, byte k of
    // the vector is byte k % 4 of lane k ~/ 4 (little-endian).
    // acc.sdot(a, b): lane i += sum over k < 4 of a.byte(4i + k) * b.byte(4i + k).
    {"i32x4.sdot", K(RayaInt32x4Sdot), 3, {I, I, I}, I, {0, 1, 2}, false},
    {"i32x4.udot", K(RayaInt32x4Udot), 3, {I, I, I}, I, {0, 1, 2}, false},
    // acc.smmla(a, b): acc as a 2 x 2 matrix (x y / z w) += A Bᵀ, where A
    // and B are 2 x 8 byte matrices (row r = bytes 8r .. 8r + 7).
    {"i32x4.smmla", K(RayaInt32x4Smmla), 3, {I, I, I}, I, {0, 1, 2}, false},
    {"i32x4.ummla", K(RayaInt32x4Ummla), 3, {I, I, I}, I, {0, 1, 2}, false},
    // usmmla: A unsigned, B signed.
    {"i32x4.usmmla", K(RayaInt32x4Usmmla), 3, {I, I, I}, I, {0, 1, 2}, false},
    // Raya (SP-024). table.tbl(indices): byte k of the result is byte
    // indices.byte(k) of table, or 0 when that index is 16 or more (TBL).
    // Same byte order as SP-018.
    {"i32x4.tbl", K(RayaInt32x4Tbl), 2, {I, I, X}, I, {0, 1, -1}, false},
};

#undef F
#undef D
#undef I
#undef R
#undef N
#undef X
#undef K

// Raya (SP-018): ops that need an optional arm64 feature.
bool FeatureEnabled(const Intrinsic& in) {
  switch (in.kind) {
    case SimdOpInstr::kRayaInt32x4Sdot:
    case SimdOpInstr::kRayaInt32x4Udot:
      return FLAG_raya_simd_dotprod;
    case SimdOpInstr::kRayaInt32x4Smmla:
    case SimdOpInstr::kRayaInt32x4Ummla:
    case SimdOpInstr::kRayaInt32x4Usmmla:
      return FLAG_raya_simd_i8mm;
    default:
      return true;
  }
}

const Intrinsic* LookupIntrinsic(const char* name) {
  for (const Intrinsic& in : kIntrinsics) {
    if (strcmp(in.name, name) == 0) return &in;
  }
  return nullptr;
}

bool TypeMatches(const AbstractType& type, Ty ty) {
  if (type.IsNull() || type.IsNullable()) return false;
  switch (ty) {
    case Ty::kF32x4:
      return type.IsFloat32x4Type();
    case Ty::kF64x2:
      return type.IsFloat64x2Type();
    case Ty::kI32x4:
      return type.IsInt32x4Type();
    case Ty::kDouble:
      return type.IsDoubleType();
    case Ty::kInt:
      return type.IsIntType();
    case Ty::kNone:
      return false;
  }
  return false;
}

// ---------------------------------------------------------------------------
// 2. Shuffle fusion.

bool IsBroadcast(Definition* def, intptr_t* lane, Definition** source) {
  SimdOpInstr* shuffle = def->AsSimdOp();
  if (shuffle == nullptr || shuffle->kind() != SimdOpInstr::kFloat32x4Shuffle) {
    return false;
  }
  switch (shuffle->mask()) {
    case 0x00:
      *lane = 0;
      break;
    case 0x55:
      *lane = 1;
      break;
    case 0xAA:
      *lane = 2;
      break;
    case 0xFF:
      *lane = 3;
      break;
    default:
      return false;
  }
  *source = shuffle->InputAt(0)->definition();
  return true;
}

bool FuseShuffles(FlowGraph* flow_graph) {
  bool changed = false;
  for (BlockIterator b = flow_graph->reverse_postorder_iterator(); !b.Done();
       b.Advance()) {
    for (ForwardInstructionIterator it(b.Current()); !it.Done(); it.Advance()) {
      SimdOpInstr* mul = it.Current()->AsSimdOp();
      if (mul == nullptr || mul->kind() != SimdOpInstr::kFloat32x4Mul) continue;
      intptr_t lane = 0;
      Definition* source = nullptr;
      Definition* other = nullptr;
      // IEEE multiplication is commutative, so either operand may be the
      // broadcast one.
      if (IsBroadcast(mul->InputAt(1)->definition(), &lane, &source)) {
        other = mul->InputAt(0)->definition();
      } else if (IsBroadcast(mul->InputAt(0)->definition(), &lane, &source)) {
        other = mul->InputAt(1)->definition();
      } else {
        continue;
      }
      SimdOpInstr* fused = SimdOpInstr::CreateRaya(
          flow_graph->zone(), SimdOpInstr::kRayaFloat32x4MulLane,
          {other, source}, lane);
      mul->ReplaceWith(fused, &it);
      changed = true;
    }
  }
  return changed;
}

// ---------------------------------------------------------------------------
// 3. Loop vectorisation.

// Four elements per vector iteration. Every double of the scalar body becomes
// two Float64x2 values (elements 0-1 and 2-3); a float becomes one Float32x4;
// a comparison becomes two 64-bit-lane masks.
struct VecValue : public ZoneObject {
  Definition* lo = nullptr;
  Definition* hi = nullptr;
  Definition* f32 = nullptr;
};

class LoopVectorizer : public ZoneObject {
 public:
  LoopVectorizer(FlowGraph* flow_graph, LoopInfo* loop)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        loop_(loop),
        header_(loop->header()->AsJoinEntry()),
        accepted_(new (zone_)
                      BitVector(zone_, flow_graph->current_ssa_temp_index())),
        arrays_(4),
        order_(4),
        values_(zone_, flow_graph->current_ssa_temp_index()),
        splats_(4) {
    values_.FillWith(nullptr, 0, flow_graph->current_ssa_temp_index());
  }

  bool Analyze();
  void Transform();
  // DiscoverBlocks may reorder a join's predecessors; put each phi input back
  // on its edge.
  void FixPhiInputs();
  bool IsHeader(JoinEntryInstr* join) const { return join == header_; }

 private:
  bool Reject(const char* why) {
    TRACE("RayaSimd: loop B%" Pd " not vectorised: %s\n", header_->block_id(),
          why);
    return false;
  }
  bool InLoop(BlockEntryInstr* block) const { return loop_->Contains(block); }
  bool IsInvariant(Definition* def) const {
    return !InLoop(def->GetBlock());
  }
  bool IsIndex(Value* value) const {
    return value->definition()->OriginalDefinition() == iv_;
  }
  bool Accepted(Definition* def) const {
    return def->HasSSATemp() && def->ssa_temp_index() < accepted_->length() &&
           accepted_->Contains(def->ssa_temp_index());
  }
  void Accept(Definition* def) { accepted_->Add(def->ssa_temp_index()); }
  // A double operand: computed by the vectorised body or loop invariant.
  bool IsDoubleOperand(Value* value) const {
    Definition* def = value->definition();
    if (def->representation() != kUnboxedDouble) return false;
    return Accepted(def) || IsInvariant(def);
  }
  bool IsTypedDataAccess(Definition* array,
                         Value* index,
                         bool index_unboxed,
                         intptr_t index_scale,
                         intptr_t cid);
  bool CheckInstruction(Instruction* instr, bool in_arm);
  bool CheckBlock(BlockEntryInstr* block, bool in_arm);

  // Transform helpers.
  Definition* Emit(Definition* def) {
    flow_graph_->AppendTo(cursor_, def, nullptr, FlowGraph::kValue);
    cursor_ = def;
    return def;
  }
  void EmitEffect(Instruction* instr) {
    flow_graph_->AppendTo(cursor_, instr, nullptr, FlowGraph::kEffect);
    cursor_ = instr;
  }
  Definition* InPreheader(Definition* def) {
    flow_graph_->InsertBefore(preheader_->last_instruction(), def, nullptr,
                              FlowGraph::kValue);
    return def;
  }
  Definition* Int(int64_t value) {
    return flow_graph_->GetConstant(
        Integer::ZoneHandle(zone_, Integer::New(value, Heap::kOld)),
        kUnboxedInt64);
  }
  Definition* Op(SimdOpInstr::Kind kind, std::initializer_list<Definition*> in) {
    return Emit(SimdOpInstr::CreateRaya(zone_, kind, in));
  }
  VecValue* Pair(Definition* def);
  VecValue* Value4(Definition* def) {
    return values_[def->ssa_temp_index()];
  }
  void SetValue(Definition* def, VecValue* value) {
    values_[def->ssa_temp_index()] = value;
  }
  Definition* SecondIndex();
  void EmitInstruction(Instruction* instr);
  void EmitSelects(JoinEntryInstr* join);

  FlowGraph* flow_graph_;
  Zone* zone_;
  LoopInfo* loop_;
  JoinEntryInstr* header_;
  BlockEntryInstr* preheader_ = nullptr;
  intptr_t pre_ = 0;  // Index of the preheader among the header's predecessors.
  BlockEntryInstr* body_ = nullptr;
  PhiInstr* iv_ = nullptr;
  Definition* start_ = nullptr;
  Definition* bound_ = nullptr;
  bool inclusive_ = false;
  Definition* increment_ = nullptr;
  CheckStackOverflowInstr* check_ = nullptr;
  intptr_t stores_ = 0;
  BitVector* accepted_;
  GrowableArray<Definition*> arrays_;
  // Body blocks in emission order; a diamond is (branch block), T, F, join.
  GrowableArray<BlockEntryInstr*> order_;

  // Transform state.
  Instruction* cursor_ = nullptr;
  PhiInstr* vi_ = nullptr;
  Definition* vi2_ = nullptr;
  ZoneGrowableArray<VecValue*> values_;
  GrowableArray<std::pair<Definition*, Definition*>> splats_;
  BlockEntryInstr* vexit_ = nullptr;
  BlockEntryInstr* vbody_end_ = nullptr;
  BlockEntryInstr* backedge_ = nullptr;
  Definition* vi_next_ = nullptr;
  // Masks of the branch that ends the current block (lo, hi).
  Definition* mask_lo_ = nullptr;
  Definition* mask_hi_ = nullptr;
};

bool LoopVectorizer::IsTypedDataAccess(Definition* array,
                                       Value* index,
                                       bool index_unboxed,
                                       intptr_t index_scale,
                                       intptr_t cid) {
  // Internal typed data only: two such objects are the same or disjoint.
  if (cid != kTypedDataFloat32ArrayCid && cid != kTypedDataFloat64ArrayCid) {
    return Reject("access to something other than Float32List/Float64List");
  }
  if (array->representation() != kTagged || !IsInvariant(array)) {
    return Reject("array is not a loop-invariant typed-data object");
  }
  const intptr_t size = cid == kTypedDataFloat32ArrayCid ? 4 : 8;
  if (!index_unboxed || index_scale != size || !IsIndex(index)) {
    return Reject("access not at the induction variable");
  }
  bool found = false;
  for (Definition* a : arrays_) {
    found = found || (a == array);
  }
  if (!found) arrays_.Add(array);
  return true;
}

bool LoopVectorizer::CheckInstruction(Instruction* instr, bool in_arm) {
  if (instr->IsCheckStackOverflow()) return !in_arm;
  if (instr == increment_) return !in_arm;
  if (auto* check = instr->AsCheckBoundBase()) {
    // Covered by the vector loop's limit (every array's length).
    if (in_arm || !IsIndex(check->index()) ||
        !IsInvariant(check->length()->definition())) {
      return Reject("bounds check that isn't length(invariant) vs i");
    }
    return true;
  }
  if (auto* load = instr->AsLoadIndexed()) {
    // Loads at i are in range in the vector loop, so arms may hold them.
    if (load->IsUntagged()) return Reject("untagged load");
    if (!IsTypedDataAccess(load->array()->definition(), load->index(),
                           load->index_unboxed(), load->index_scale(),
                           load->class_id())) {
      return false;
    }
    Accept(load);
    return true;
  }
  if (auto* store = instr->AsStoreIndexed()) {
    if (in_arm) return Reject("store inside an if");
    if (!IsTypedDataAccess(store->array()->definition(), store->index(),
                           store->index_unboxed(), store->index_scale(),
                           store->class_id())) {
      return false;
    }
    Definition* value = store->value()->definition();
    const bool f32 = store->class_id() == kTypedDataFloat32ArrayCid;
    if (!Accepted(value) ||
        value->representation() != (f32 ? kUnboxedFloat : kUnboxedDouble)) {
      return Reject("stored value is not computed by the loop body");
    }
    stores_++;
    return true;
  }
  if (auto* op = instr->AsBinaryDoubleOp()) {
    switch (op->op_kind()) {
      case Token::kADD:
      case Token::kSUB:
      case Token::kMUL:
      case Token::kDIV:
        break;
      default:
        return Reject("binary double op");
    }
    if (op->representation() != kUnboxedDouble ||
        !IsDoubleOperand(op->left()) || !IsDoubleOperand(op->right())) {
      return Reject("binary double operands");
    }
    Accept(op);
    return true;
  }
  if (auto* op = instr->AsUnaryDoubleOp()) {
    switch (op->op_kind()) {
      case Token::kNEGATE:
      case Token::kSQRT:
      case Token::kSQUARE:
        break;
      default:
        return Reject("unary double op");
    }
    if (op->representation() != kUnboxedDouble ||
        !IsDoubleOperand(op->value())) {
      return Reject("unary double operand");
    }
    Accept(op);
    return true;
  }
  if (auto* conv = instr->AsFloatToDouble()) {
    Definition* in = conv->value()->definition();
    if (!Accepted(in) || in->representation() != kUnboxedFloat) {
      return Reject("float operand not computed by the loop body");
    }
    Accept(conv);
    return true;
  }
  if (auto* conv = instr->AsDoubleToFloat()) {
    if (!IsDoubleOperand(conv->value())) return Reject("double operand");
    Accept(conv);
    return true;
  }
  return Reject(instr->DebugName());
}

bool LoopVectorizer::CheckBlock(BlockEntryInstr* block, bool in_arm) {
  if (!InLoop(block)) return Reject("block outside the loop");
  order_.Add(block);
  for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
    Instruction* instr = it.Current();
    if (instr == block->last_instruction()) break;
    if (!CheckInstruction(instr, in_arm)) return false;
  }
  return true;
}

bool LoopVectorizer::Analyze() {
  if (header_ == nullptr || loop_->inner() != nullptr) {
    return Reject("not an innermost loop");
  }
  if (header_->InsideTryBlock() || header_->PredecessorCount() != 2) {
    return Reject("header shape");
  }
  // The preheader may be either predecessor (loop versioning puts it second).
  pre_ = InLoop(header_->PredecessorAt(0)) ? 1 : 0;
  preheader_ = header_->PredecessorAt(pre_);
  if (InLoop(preheader_) || !InLoop(header_->PredecessorAt(1 - pre_)) ||
      !preheader_->last_instruction()->IsGoto()) {
    return Reject("no single preheader");
  }

  // Exactly one phi: the induction variable, i + 1 per iteration.
  if (header_->phis() == nullptr) return Reject("no induction variable");
  for (PhiInstr* phi : *header_->phis()) {
    if (!phi->is_alive()) continue;
    if (iv_ != nullptr) return Reject("loop-carried value other than i");
    iv_ = phi;
  }
  if (iv_ == nullptr || iv_->representation() != kUnboxedInt64) {
    return Reject("induction variable is not an int64 phi");
  }
  start_ = iv_->InputAt(pre_)->definition();
  increment_ = iv_->InputAt(1 - pre_)->definition();
  auto* add = increment_->AsBinaryInt64Op();
  if (add == nullptr || add->op_kind() != Token::kADD) {
    return Reject("induction step is not i + 1");
  }
  Definition* one = nullptr;
  if (add->left()->definition() == iv_) {
    one = add->right()->definition();
  } else if (add->right()->definition() == iv_) {
    one = add->left()->definition();
  }
  if (one == nullptr || !one->IsConstant() ||
      !one->AsConstant()->value().IsInteger() ||
      Integer::Cast(one->AsConstant()->value()).Value() != 1) {
    return Reject("induction step is not i + 1");
  }
  for (Value* use = increment_->input_use_list(); use != nullptr;
       use = use->next_use()) {
    if (use->instruction() != iv_) return Reject("i + 1 used in the body");
  }
  // start >= 0: the vector loop has no bounds checks below index 0.
  bool non_negative = RangeUtils::IsPositive(start_->range());
  if (start_->IsConstant() && start_->AsConstant()->value().IsInteger()) {
    non_negative = Integer::Cast(start_->AsConstant()->value()).Value() >= 0;
  }
  if (!non_negative) return Reject("start may be negative");

  // Header: [CheckStackOverflow] Branch(i < n).
  for (ForwardInstructionIterator it(header_); !it.Done(); it.Advance()) {
    Instruction* instr = it.Current();
    if (instr == header_->last_instruction()) break;
    if (instr->IsCheckStackOverflow() && check_ == nullptr) {
      check_ = instr->AsCheckStackOverflow();
      continue;
    }
    return Reject("header holds more than the loop test");
  }
  BranchInstr* branch = header_->last_instruction()->AsBranch();
  if (branch == nullptr) return Reject("header doesn't end in a branch");
  RelationalOpInstr* test = branch->condition()->AsRelationalOp();
  if (test == nullptr || test->input_representation() != kUnboxedInt64) {
    return Reject("loop test is not an int64 comparison");
  }
  if (test->left()->definition() == iv_ &&
      (test->kind() == Token::kLT || test->kind() == Token::kLTE)) {
    bound_ = test->right()->definition();
    inclusive_ = test->kind() == Token::kLTE;
  } else if (test->right()->definition() == iv_ &&
             (test->kind() == Token::kGT || test->kind() == Token::kGTE)) {
    bound_ = test->left()->definition();
    inclusive_ = test->kind() == Token::kGTE;
  } else {
    return Reject("loop test is not i < n");
  }
  if (!IsInvariant(bound_)) return Reject("loop bound is not invariant");
  body_ = branch->true_successor();
  if (!InLoop(body_) || InLoop(branch->false_successor())) {
    return Reject("loop test doesn't exit on false");
  }

  // Body: blocks and diamonds, ending with the back edge.
  BlockEntryInstr* block = body_;
  while (true) {
    if (!CheckBlock(block, /*in_arm=*/false)) return false;
    Instruction* last = block->last_instruction();
    if (auto* go = last->AsGoto()) {
      if (go->successor() == header_) break;
      return Reject("join without a diamond");
    }
    auto* fork = last->AsBranch();
    if (fork == nullptr) return Reject("block end");
    ComparisonInstr* cmp = fork->condition()->AsComparison();
    if (cmp == nullptr || cmp->input_representation() != kUnboxedDouble ||
        !(cmp->IsRelationalOp() || cmp->IsEqualityCompare()) ||
        !IsDoubleOperand(cmp->left()) || !IsDoubleOperand(cmp->right())) {
      return Reject("if condition is not a double comparison");
    }
    BlockEntryInstr* arms[2] = {fork->true_successor(),
                                fork->false_successor()};
    JoinEntryInstr* join = nullptr;
    for (BlockEntryInstr* arm : arms) {
      if (arm->PredecessorCount() != 1 || !CheckBlock(arm, /*in_arm=*/true)) {
        return Reject("if arm");
      }
      auto* go = arm->last_instruction()->AsGoto();
      if (go == nullptr || go->successor() == header_ ||
          (join != nullptr && go->successor() != join)) {
        return Reject("if arms don't meet in one join");
      }
      join = go->successor();
    }
    if (join->PredecessorCount() != 2 || !InLoop(join)) {
      return Reject("join shape");
    }
    if (join->phis() != nullptr) {
      for (PhiInstr* phi : *join->phis()) {
        if (!phi->is_alive()) continue;
        if (phi->representation() != kUnboxedDouble ||
            !IsDoubleOperand(phi->InputAt(0)) ||
            !IsDoubleOperand(phi->InputAt(1))) {
          return Reject("join phi is not a double");
        }
        Accept(phi);
      }
    }
    block = join;
  }

  // Every loop block visited (nothing hidden behind other edges), and no
  // value computed in the loop is used after it except i.
  intptr_t loop_blocks = 0;
  for (BlockIterator b = flow_graph_->reverse_postorder_iterator(); !b.Done();
       b.Advance()) {
    if (InLoop(b.Current())) loop_blocks++;
  }
  if (loop_blocks != order_.length() + 1) return Reject("unvisited blocks");
  for (BlockEntryInstr* b : order_) {
    for (ForwardInstructionIterator it(b); !it.Done(); it.Advance()) {
      Definition* def = it.Current()->AsDefinition();
      if (def == nullptr || def == increment_) continue;
      for (Value* use = def->input_use_list(); use != nullptr;
           use = use->next_use()) {
        if (!InLoop(use->instruction()->GetBlock())) {
          return Reject("value used after the loop");
        }
      }
      if (def->env_use_list() != nullptr) return Reject("environment use");
    }
    if (auto* join = b->AsJoinEntry()) {
      if (join->phis() == nullptr) continue;
      for (PhiInstr* phi : *join->phis()) {
        for (Value* use = phi->input_use_list(); use != nullptr;
             use = use->next_use()) {
          if (!InLoop(use->instruction()->GetBlock())) {
            return Reject("value used after the loop");
          }
        }
      }
    }
  }
  if (stores_ == 0) return Reject("no stores");
  TRACE("RayaSimd: vectorising loop B%" Pd " (%" Pd " blocks, %" Pd
        " arrays, %" Pd " stores)\n",
        header_->block_id(), order_.length(), arrays_.length(), stores_);
  return true;
}

VecValue* LoopVectorizer::Pair(Definition* def) {
  if (IsInvariant(def)) {
    ASSERT(def->representation() == kUnboxedDouble);
    for (auto& s : splats_) {
      if (s.first == def) {
        auto* v = new (zone_) VecValue();
        v->lo = v->hi = s.second;
        return v;
      }
    }
    Definition* splat = InPreheader(
        SimdOpInstr::CreateRaya(zone_, SimdOpInstr::kFloat64x2Splat, {def}));
    splats_.Add({def, splat});
    auto* v = new (zone_) VecValue();
    v->lo = v->hi = splat;
    return v;
  }
  VecValue* v = Value4(def);
  ASSERT(v != nullptr && v->lo != nullptr);
  return v;
}

Definition* LoopVectorizer::SecondIndex() {
  if (vi2_ == nullptr) {
    vi2_ = Emit(new (zone_) BinaryInt64OpInstr(Token::kADD, new (zone_) Value(vi_),
                                               new (zone_) Value(Int(2)),
                                               DeoptId::kNone));
  }
  return vi2_;
}

void LoopVectorizer::EmitInstruction(Instruction* instr) {
  if (instr->IsCheckStackOverflow() || instr->IsCheckBoundBase() ||
      instr == increment_) {
    return;
  }
  auto* v = new (zone_) VecValue();
  if (auto* load = instr->AsLoadIndexed()) {
    Definition* array = load->array()->definition();
    if (load->class_id() == kTypedDataFloat32ArrayCid) {
      v->f32 = Emit(new (zone_) LoadIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(vi_),
          /*index_unboxed=*/true, /*index_scale=*/4,
          kTypedDataFloat32x4ArrayCid, kAlignedAccess, DeoptId::kNone,
          load->source()));
    } else {
      v->lo = Emit(new (zone_) LoadIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(vi_), true, 8,
          kTypedDataFloat64x2ArrayCid, kAlignedAccess, DeoptId::kNone,
          load->source()));
      v->hi = Emit(new (zone_) LoadIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(SecondIndex()), true, 8,
          kTypedDataFloat64x2ArrayCid, kAlignedAccess, DeoptId::kNone,
          load->source()));
    }
    SetValue(load, v);
  } else if (auto* store = instr->AsStoreIndexed()) {
    Definition* array = store->array()->definition();
    Definition* value = store->value()->definition();
    if (store->class_id() == kTypedDataFloat32ArrayCid) {
      EmitEffect(new (zone_) StoreIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(vi_),
          new (zone_) Value(Value4(value)->f32), kNoStoreBarrier, true, 4,
          kTypedDataFloat32x4ArrayCid, kAlignedAccess, DeoptId::kNone,
          store->source()));
    } else {
      VecValue* p = Pair(value);
      EmitEffect(new (zone_) StoreIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(vi_),
          new (zone_) Value(p->lo), kNoStoreBarrier, true, 8,
          kTypedDataFloat64x2ArrayCid, kAlignedAccess, DeoptId::kNone,
          store->source()));
      EmitEffect(new (zone_) StoreIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(SecondIndex()),
          new (zone_) Value(p->hi), kNoStoreBarrier, true, 8,
          kTypedDataFloat64x2ArrayCid, kAlignedAccess, DeoptId::kNone,
          store->source()));
    }
  } else if (auto* op = instr->AsBinaryDoubleOp()) {
    SimdOpInstr::Kind kind = SimdOpInstr::kIllegalSimdOp;
    switch (op->op_kind()) {
      case Token::kADD:
        kind = SimdOpInstr::kFloat64x2Add;
        break;
      case Token::kSUB:
        kind = SimdOpInstr::kFloat64x2Sub;
        break;
      case Token::kMUL:
        kind = SimdOpInstr::kFloat64x2Mul;
        break;
      case Token::kDIV:
        kind = SimdOpInstr::kFloat64x2Div;
        break;
      default:
        UNREACHABLE();
    }
    VecValue* a = Pair(op->left()->definition());
    VecValue* b = Pair(op->right()->definition());
    v->lo = Op(kind, {a->lo, b->lo});
    v->hi = Op(kind, {a->hi, b->hi});
    SetValue(op, v);
  } else if (auto* op = instr->AsUnaryDoubleOp()) {
    VecValue* a = Pair(op->value()->definition());
    switch (op->op_kind()) {
      case Token::kNEGATE:
        v->lo = Op(SimdOpInstr::kFloat64x2Negate, {a->lo});
        v->hi = Op(SimdOpInstr::kFloat64x2Negate, {a->hi});
        break;
      case Token::kSQRT:
        v->lo = Op(SimdOpInstr::kFloat64x2Sqrt, {a->lo});
        v->hi = Op(SimdOpInstr::kFloat64x2Sqrt, {a->hi});
        break;
      case Token::kSQUARE:
        v->lo = Op(SimdOpInstr::kFloat64x2Mul, {a->lo, a->lo});
        v->hi = Op(SimdOpInstr::kFloat64x2Mul, {a->hi, a->hi});
        break;
      default:
        UNREACHABLE();
    }
    SetValue(op, v);
  } else if (auto* conv = instr->AsFloatToDouble()) {
    Definition* f = Value4(conv->value()->definition())->f32;
    v->lo = Op(SimdOpInstr::kFloat32x4ToFloat64x2, {f});
    v->hi = Op(SimdOpInstr::kRayaFloat32x4HighToFloat64x2, {f});
    SetValue(conv, v);
  } else if (auto* conv = instr->AsDoubleToFloat()) {
    VecValue* a = Pair(conv->value()->definition());
    v->f32 = Op(SimdOpInstr::kRayaFloat64x2PairToFloat32x4, {a->lo, a->hi});
    SetValue(conv, v);
  } else {
    UNREACHABLE();
  }
}

void LoopVectorizer::EmitSelects(JoinEntryInstr* join) {
  if (join->phis() == nullptr) return;
  for (PhiInstr* phi : *join->phis()) {
    if (!phi->is_alive()) continue;
    // order_ holds ..., branch block, true arm, false arm, join.
    intptr_t at = 0;
    while (order_[at] != join) at++;
    BlockEntryInstr* true_arm = order_[at - 2];
    const intptr_t t = join->PredecessorAt(0) == true_arm ? 0 : 1;
    VecValue* a = Pair(phi->InputAt(t)->definition());
    VecValue* b = Pair(phi->InputAt(1 - t)->definition());
    auto* v = new (zone_) VecValue();
    v->lo = Op(SimdOpInstr::kRayaFloat64x2Select, {mask_lo_, a->lo, b->lo});
    v->hi = Op(SimdOpInstr::kRayaFloat64x2Select, {mask_hi_, a->hi, b->hi});
    SetValue(phi, v);
  }
}

void LoopVectorizer::Transform() {
  // Preheader: limit = max(min(n (+1), length of every array), 0) - 3; the
  // vector loop runs while vi < limit, i.e. vi + 4 <= every bound.
  Definition* m = bound_;
  if (inclusive_) {
    m = InPreheader(new (zone_) BinaryInt64OpInstr(
        Token::kADD, new (zone_) Value(m), new (zone_) Value(Int(1)),
        DeoptId::kNone));
  }
  for (Definition* array : arrays_) {
    Definition* length = InPreheader(new (zone_) LoadFieldInstr(
        new (zone_) Value(array), Slot::TypedDataBase_length(),
        InnerPointerAccess::kNotUntagged, header_->source()));
    m = InPreheader(new (zone_) MathMinMaxInstr(
        MethodRecognizer::kMathMin, new (zone_) Value(m),
        new (zone_) Value(length), DeoptId::kNone, kUnboxedInt64));
  }
  m = InPreheader(new (zone_) MathMinMaxInstr(
      MethodRecognizer::kMathMax, new (zone_) Value(m),
      new (zone_) Value(Int(0)), DeoptId::kNone, kUnboxedInt64));
  Definition* limit = InPreheader(new (zone_) BinaryInt64OpInstr(
      Token::kSUB, new (zone_) Value(m), new (zone_) Value(Int(3)),
      DeoptId::kNone));

  const intptr_t try_index = preheader_->try_index();
  auto* vheader = new (zone_) JoinEntryInstr(flow_graph_->allocate_block_id(),
                                             try_index, DeoptId::kNone);
  auto* vbody = new (zone_) TargetEntryInstr(flow_graph_->allocate_block_id(),
                                             try_index, DeoptId::kNone);
  auto* vexit = new (zone_) TargetEntryInstr(flow_graph_->allocate_block_id(),
                                             try_index, DeoptId::kNone);
  preheader_->last_instruction()->AsGoto()->set_successor(vheader);

  // vi = phi(start, vi + 4).
  vi_ = new (zone_) PhiInstr(vheader, 2);
  flow_graph_->AllocateSSAIndex(vi_);
  vi_->mark_alive();
  vi_->set_representation(kUnboxedInt64);
  vi_->SetInputAt(0, new (zone_) Value(start_));
  start_->AddInputUse(vi_->InputAt(0));
  vheader->InsertPhi(vi_);

  cursor_ = vheader;
  if (check_ != nullptr) {
    EmitEffect(new (zone_) CheckStackOverflowInstr(
        check_->source(), check_->stack_depth(), check_->loop_depth(),
        DeoptId::kNone, CheckStackOverflowInstr::kOsrAndPreemption));
  }
  auto* test = new (zone_) RelationalOpInstr(
      header_->source(), Token::kLT, new (zone_) Value(vi_),
      new (zone_) Value(limit), kUnboxedInt64, DeoptId::kNone);
  auto* branch = new (zone_) BranchInstr(test, DeoptId::kNone);
  cursor_->AppendInstruction(branch);
  vheader->set_last_instruction(branch);
  *branch->true_successor_address() = vbody;
  *branch->false_successor_address() = vexit;

  // The vector body, block by block in the scalar body's order.
  cursor_ = vbody;
  for (intptr_t i = 0; i < order_.length(); i++) {
    BlockEntryInstr* block = order_[i];
    if (auto* join = block->AsJoinEntry()) EmitSelects(join);
    for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
      Instruction* instr = it.Current();
      if (instr == block->last_instruction()) break;
      EmitInstruction(instr);
    }
    if (auto* fork = block->last_instruction()->AsBranch()) {
      ComparisonInstr* cmp = fork->condition()->AsComparison();
      SimdOpInstr::Kind kind = SimdOpInstr::kIllegalSimdOp;
      switch (cmp->kind()) {
        case Token::kLT:
          kind = SimdOpInstr::kRayaFloat64x2LessThan;
          break;
        case Token::kLTE:
          kind = SimdOpInstr::kRayaFloat64x2LessThanOrEqual;
          break;
        case Token::kGT:
          kind = SimdOpInstr::kRayaFloat64x2GreaterThan;
          break;
        case Token::kGTE:
          kind = SimdOpInstr::kRayaFloat64x2GreaterThanOrEqual;
          break;
        case Token::kEQ:
          kind = SimdOpInstr::kRayaFloat64x2Equal;
          break;
        case Token::kNE:
          kind = SimdOpInstr::kRayaFloat64x2NotEqual;
          break;
        default:
          UNREACHABLE();
      }
      VecValue* a = Pair(cmp->left()->definition());
      VecValue* b = Pair(cmp->right()->definition());
      mask_lo_ = Op(kind, {a->lo, b->lo});
      mask_hi_ = Op(kind, {a->hi, b->hi});
    }
  }
  Definition* next = Emit(new (zone_) BinaryInt64OpInstr(
      Token::kADD, new (zone_) Value(vi_), new (zone_) Value(Int(4)),
      DeoptId::kNone));
  vi_->SetInputAt(1, new (zone_) Value(next));
  next->AddInputUse(vi_->InputAt(1));
  vi_next_ = next;
  vbody_end_ = vbody;
  vexit_ = vexit;
  backedge_ = header_->PredecessorAt(1 - pre_);
  auto* back = new (zone_) GotoInstr(vheader, DeoptId::kNone);
  cursor_->AppendInstruction(back);
  vbody->set_last_instruction(back);

  // The scalar loop starts where the vector loop stopped.
  auto* to_scalar = new (zone_) GotoInstr(header_, DeoptId::kNone);
  vexit->AppendInstruction(to_scalar);
  vexit->set_last_instruction(to_scalar);
  Value* input = iv_->InputAt(pre_);
  input->RemoveFromUseList();
  Value* from_vector = new (zone_) Value(vi_);
  iv_->SetInputAt(pre_, from_vector);
  vi_->AddInputUse(from_vector);
}

static void SetPhiInputs(PhiInstr* phi,
                         BlockEntryInstr* first_pred,
                         Definition* first,
                         Definition* second) {
  JoinEntryInstr* join = phi->block();
  ASSERT(join->PredecessorCount() == 2);
  const bool swap = join->PredecessorAt(0) != first_pred;
  Definition* want[2] = {swap ? second : first, swap ? first : second};
  for (intptr_t i = 0; i < 2; i++) {
    if (phi->InputAt(i)->definition() == want[i]) continue;
    Zone* zone = Thread::Current()->zone();
    phi->InputAt(i)->RemoveFromUseList();
    Value* v = new (zone) Value(want[i]);
    phi->SetInputAt(i, v);
    want[i]->AddInputUse(v);
  }
}

void LoopVectorizer::FixPhiInputs() {
  SetPhiInputs(vi_, preheader_, start_, vi_next_);
  ASSERT(vbody_end_->last_instruction()->AsGoto()->successor() ==
         vi_->block());
  SetPhiInputs(iv_, vexit_, vi_, increment_);
  ASSERT(backedge_ != nullptr);
}

bool VectorizeLoops(FlowGraph* flow_graph) {
  const LoopHierarchy& loops = flow_graph->GetLoopHierarchy();
  GrowableArray<LoopVectorizer*> todo;
  for (BlockEntryInstr* header : loops.headers()) {
    auto* v = new (flow_graph->zone())
        LoopVectorizer(flow_graph, header->loop_info());
    if (v->Analyze()) todo.Add(v);
  }
  if (todo.is_empty()) return false;
  // Predecessor order of every other join, to restore phi inputs after
  // DiscoverBlocks (which may visit predecessors in a new order).
  struct JoinPreds {
    JoinEntryInstr* join;
    GrowableArray<BlockEntryInstr*> preds;
  };
  GrowableArray<JoinPreds*> joins;
  for (BlockIterator b = flow_graph->reverse_postorder_iterator(); !b.Done();
       b.Advance()) {
    JoinEntryInstr* join = b.Current()->AsJoinEntry();
    if (join == nullptr || join->phis() == nullptr) continue;
    bool header = false;
    for (LoopVectorizer* v : todo) header = header || v->IsHeader(join);
    if (header) continue;
    auto* jp = new JoinPreds();
    jp->join = join;
    for (intptr_t i = 0; i < join->PredecessorCount(); i++) {
      jp->preds.Add(join->PredecessorAt(i));
    }
    joins.Add(jp);
  }
  for (LoopVectorizer* v : todo) {
    v->Transform();
  }
  flow_graph->DiscoverBlocks();
  for (LoopVectorizer* v : todo) {
    v->FixPhiInputs();
  }
  for (JoinPreds* jp : joins) {
    JoinEntryInstr* join = jp->join;
    RELEASE_ASSERT(join->PredecessorCount() == jp->preds.length());
    bool same = true;
    for (intptr_t i = 0; i < jp->preds.length(); i++) {
      same = same && join->PredecessorAt(i) == jp->preds[i];
    }
    if (same) continue;
    for (PhiInstr* phi : *join->phis()) {
      GrowableArray<Definition*> old_inputs;
      for (intptr_t i = 0; i < phi->InputCount(); i++) {
        old_inputs.Add(phi->InputAt(i)->definition());
      }
      for (intptr_t i = 0; i < phi->InputCount(); i++) {
        intptr_t k = 0;
        while (jp->preds[k] != join->PredecessorAt(i)) k++;
        Value* v = phi->InputAt(i);
        v->RemoveFromUseList();
        Value* nv = new (flow_graph->zone()) Value(old_inputs[k]);
        phi->SetInputAt(i, nv);
        old_inputs[k]->AddInputUse(nv);
      }
    }
  }
  for (JoinPreds* jp : joins) delete jp;
  GrowableArray<BitVector*> dominance_frontier;
  flow_graph->ComputeDominators(&dominance_frontier);
  flow_graph->ResetLoopHierarchy();
  return true;
}

}  // namespace

bool RayaSimd::TryReplaceStaticCall(FlowGraph* flow_graph,
                                  ForwardInstructionIterator* iterator,
                                  StaticCallInstr* call) {
  if (!FLAG_raya_simd || !FlowGraphCompiler::SupportsUnboxedSimd128()) {
    return false;
  }
  const Function& function = call->function();
  if (!function.has_pragma() || !function.is_static() ||
      function.IsGeneric() || function.HasOptionalParameters()) {
    return false;
  }
  Thread* thread = Thread::Current();
  Zone* zone = flow_graph->zone();
  const String& pragma = String::Handle(zone, Symbols::New(thread, "raya:simd"));
  Object& options = Object::Handle(zone);
  if (!Library::FindPragma(thread, /*only_core=*/false, function, pragma,
                           /*multiple=*/false, &options) ||
      !options.IsString()) {
    return false;
  }
  const char* name = String::Cast(options).ToCString();
  const Intrinsic* in = LookupIntrinsic(name);
  if (in == nullptr || function.NumParameters() != in->arity ||
      call->ArgumentCount() != in->arity || call->type_args_len() != 0) {
    TRACE("RayaSimd: %s: no intrinsic for '%s' with this signature\n",
          function.ToCString(), name);
    return false;
  }
  if (!FeatureEnabled(*in)) {
    TRACE("RayaSimd: %s: '%s' is off for this target (its Raya body runs)\n",
          function.ToCString(), name);
    return false;
  }
  AbstractType& type = AbstractType::Handle(zone);
  for (intptr_t i = 0; i < in->arity; i++) {
    type = function.ParameterTypeAt(i);
    if (!TypeMatches(type, in->params[i])) {
      TRACE("RayaSimd: %s: parameter %" Pd " doesn't match '%s'\n",
            function.ToCString(), i, name);
      return false;
    }
  }
  type = function.result_type();
  if (!TypeMatches(type, in->result)) {
    TRACE("RayaSimd: %s: result doesn't match '%s'\n", function.ToCString(),
          name);
    return false;
  }
  intptr_t mask = 0;
  if (in->shift) {
    Definition* amount = call->ArgumentAt(1)->OriginalDefinition();
    if (!amount->IsConstant() || !amount->AsConstant()->value().IsSmi()) {
      return false;
    }
    mask = Smi::Cast(amount->AsConstant()->value()).Value();
    if (mask < 0 || mask > 31) return false;
  }
  Definition* args[3] = {};
  intptr_t n = 0;
  for (intptr_t i = 0; i < 3 && in->order[i] >= 0; i++) {
    args[n++] = call->ArgumentAt(in->order[i]);
  }
  SimdOpInstr* op = nullptr;
  switch (n) {
    case 1:
      op = SimdOpInstr::CreateRaya(zone, in->kind, {args[0]}, mask,
                                 call->deopt_id());
      break;
    case 2:
      op = SimdOpInstr::CreateRaya(zone, in->kind, {args[0], args[1]}, mask,
                                 call->deopt_id());
      break;
    case 3:
      op = SimdOpInstr::CreateRaya(zone, in->kind, {args[0], args[1], args[2]},
                                 mask, call->deopt_id());
      break;
    default:
      UNREACHABLE();
  }
  TRACE("RayaSimd: %s -> %s\n", function.ToCString(), name);
  call->ReplaceWith(op, iterator);
  return true;
}

bool RayaSimd::Optimize(FlowGraph* flow_graph) {
  if (!FLAG_raya_simd || !FlowGraphCompiler::SupportsUnboxedSimd128()) {
    return false;
  }
  bool changed = FuseShuffles(flow_graph);
  if (FLAG_raya_simd_vectorize && CompilerState::Current().is_aot() &&
      !flow_graph->IsCompiledForOsr()) {
    changed = VectorizeLoops(flow_graph) || changed;
  }
  return changed;
}

#else  // defined(TARGET_ARCH_ARM64)

bool RayaSimd::TryReplaceStaticCall(FlowGraph* flow_graph,
                                  ForwardInstructionIterator* iterator,
                                  StaticCallInstr* call) {
  return false;
}

bool RayaSimd::Optimize(FlowGraph* flow_graph) {
  return false;
}

#endif  // defined(TARGET_ARCH_ARM64)

}  // namespace dart
