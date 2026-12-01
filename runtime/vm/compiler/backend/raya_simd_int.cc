// Raya (SP-034): the integer loop vectoriser. See raya_simd.h, section 4.

#include "vm/compiler/backend/raya_simd.h"

#include <limits>

#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/loops.h"
#include "vm/compiler/backend/range_analysis.h"
#include "vm/compiler/backend/raya_simd_int_ops.h"
#include "vm/object.h"
#include "vm/os.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_simd_int_vectorize,
            true,
            "Raya: vectorise integer typed-data loops: element-wise "
            "arithmetic, sum / and / or / xor reductions, dot products and "
            "convolution-shaped loops (AOT, arm64 and x64).");
DECLARE_FLAG(bool, trace_raya_simd);

const char* RayaIntOpName(RayaIntOp op) {
  static const char* const kNames[] = {
      "add",     "sub",     "mul",     "and",     "or",      "xor",
      "narrow",  "umullo",  "umulhi",  "smullo",  "smulhi",  "uaddwlo",
      "uaddwhi", "saddwlo", "saddwhi", "neg",     "not",     "shl",
      "ushr",    "sshr",    "uextlo",  "uexthi",  "sextlo",  "sexthi",
      "uaddp",   "saddp",   "uaccp",   "saccp",   "mla",     "umlallo",
      "umlalhi", "smlallo", "smlalhi", "udot",    "sdot",    "radd",
      "rand",    "ror",     "rxor"};
  static_assert(sizeof(kNames) / sizeof(kNames[0]) ==
                    static_cast<size_t>(RayaIntOp::kCount),
                "one name per RayaIntOp");
  const intptr_t i = static_cast<intptr_t>(op);
  return (0 <= i && i < static_cast<intptr_t>(RayaIntOp::kCount)) ? kNames[i]
                                                                   : "?";
}

#if defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)

#define TRACE(...)                                                             \
  do {                                                                         \
    if (FLAG_trace_raya_simd) THR_Print(__VA_ARGS__);                          \
  } while (false)

namespace {

constexpr int64_t kMinInt64 = std::numeric_limits<int64_t>::min();
constexpr int64_t kMaxInt64 = std::numeric_limits<int64_t>::max();
constexpr intptr_t kMaxParts = 8;

// The integer element types the vectoriser reads and writes.
bool IntElement(intptr_t cid, intptr_t* bytes, bool* is_unsigned) {
  switch (cid) {
    case kTypedDataInt8ArrayCid:
      *bytes = 1;
      *is_unsigned = false;
      return true;
    case kTypedDataUint8ArrayCid:
      *bytes = 1;
      *is_unsigned = true;
      return true;
    case kTypedDataInt16ArrayCid:
      *bytes = 2;
      *is_unsigned = false;
      return true;
    case kTypedDataUint16ArrayCid:
      *bytes = 2;
      *is_unsigned = true;
      return true;
    case kTypedDataInt32ArrayCid:
      *bytes = 4;
      *is_unsigned = false;
      return true;
    case kTypedDataUint32ArrayCid:
      *bytes = 4;
      *is_unsigned = true;
      return true;
    case kTypedDataInt64ArrayCid:
    case kTypedDataUint64ArrayCid:  // read and written as int64 bits
      *bytes = 8;
      *is_unsigned = false;
      return true;
    default:
      return false;
  }
}

// An exact interval of int64 values, [lo, hi].
struct Interval {
  int64_t lo = kMinInt64;
  int64_t hi = kMaxInt64;
  bool IsFull() const { return lo == kMinInt64 && hi == kMaxInt64; }
  static Interval Full() { return Interval(); }
  static Interval Of(int64_t lo, int64_t hi) {
    Interval r;
    r.lo = lo;
    r.hi = hi;
    return r;
  }
  // [lo, hi] if both fit in int64, else full (the int64 op may wrap).
  static Interval Checked(__int128 lo, __int128 hi) {
    if (lo < kMinInt64 || hi > kMaxInt64) return Full();
    return Of(static_cast<int64_t>(lo), static_cast<int64_t>(hi));
  }
  // The value range of a 32-bit representation.
  static Interval OfRep(Representation rep) {
    if (rep == kUnboxedInt32) return Of(kMinInt32, kMaxInt32);
    if (rep == kUnboxedUint32) return Of(0, kMaxUint32);
    return Full();
  }
  bool Within(const Interval& other) const {
    return other.lo <= lo && hi <= other.hi;
  }
  uint64_t Magnitude() const {
    const uint64_t a = lo < 0 ? 0 - static_cast<uint64_t>(lo) : lo;
    const uint64_t b = hi < 0 ? 0 - static_cast<uint64_t>(hi) : hi;
    return a > b ? a : b;
  }
};

// The narrowest lane width (8, 16, 32, 64) holding every value of [iv]
// exactly, zero-extended (unsigned) if possible, else sign-extended.
intptr_t ExactWidth(const Interval& iv, bool* is_unsigned) {
  for (intptr_t bits = 8; bits <= 32; bits *= 2) {
    if (iv.lo >= 0 && static_cast<uint64_t>(iv.hi) < (uint64_t{1} << bits)) {
      *is_unsigned = true;
      return bits;
    }
    const int64_t half = int64_t{1} << (bits - 1);
    if (iv.lo >= -half && iv.hi < half) {
      *is_unsigned = false;
      return bits;
    }
  }
  *is_unsigned = iv.lo >= 0;
  return 64;
}

// Whether [iv] is exact in lanes of [bits], and how it extends.
bool ExactIn(const Interval& iv, intptr_t bits, bool* is_unsigned) {
  bool u = false;
  const intptr_t w = ExactWidth(iv, &u);
  if (w > bits) return false;
  if (w == bits || bits == 64) {
    *is_unsigned = u;
    return true;
  }
  // Narrower: unsigned values below 2^w are also exact (and non-negative)
  // as wider signed lanes; keep the sign rule of the narrowest fit.
  *is_unsigned = u;
  return true;
}

// A vector value: V elements in [n] registers of [width]-bit lanes.
struct IVec : public ZoneObject {
  intptr_t width = 0;
  intptr_t n = 0;
  Definition* p[kMaxParts] = {};
};

// What the vectoriser knows about one integer value of the loop body.
struct IInfo : public ZoneObject {
  Definition* def = nullptr;
  Interval iv;
  intptr_t demand = 0;  // bits of the value its uses need (8 .. 64)
  intptr_t width = 0;   // lane width it is computed in
  bool fused = false;   // computed inside its single use (MLA, dot)
  // Transform state: the value at each lane width (index log2(width) - 3).
  IVec* at[4] = {};
};

// An access a[i + off] (off == nullptr: a[i]).
struct Access : public ZoneObject {
  Definition* array = nullptr;
  Definition* offset = nullptr;  // loop invariant, int64
  bool negate = false;           // a[i - off]
  intptr_t cid = kIllegalCid;
  intptr_t bytes = 0;
  bool is_unsigned = false;
  bool is_store = false;
};

// A bounds check of the loop: length (invariant) or array's length, at
// i + offset.
struct Bound : public ZoneObject {
  Definition* length = nullptr;
  Definition* array = nullptr;
  Definition* offset = nullptr;
};

// s = phi(s0, s op x).
struct IntReduction : public ZoneObject {
  PhiInstr* phi = nullptr;
  Definition* init = nullptr;
  Definition* step = nullptr;
  Definition* operand = nullptr;  // x
  Token::Kind op = Token::kADD;   // kADD, kSUB (s - x), kBIT_AND/OR/XOR
  // The step's representation: an int32 / uint32 step keeps s in 32 bits
  // (range analysis narrowed it), so the result is taken modulo 2^32.
  Representation rep = kUnboxedInt64;
  bool seen = false;
  // A dot product: x = a * b, a and b exact bytes of one signedness.
  bool dot = false;
  bool dot_unsigned = false;
  // Transform state.
  PhiInstr* acc = nullptr;
  Definition* identity = nullptr;
  Definition* next = nullptr;
  Definition* result = nullptr;
};

class IntLoopVectorizer : public RayaLoopTransform {
 public:
  IntLoopVectorizer(FlowGraph* flow_graph, LoopInfo* loop)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        loop_(loop),
        header_(loop->header()->AsJoinEntry()),
        info_(zone_, flow_graph->current_ssa_temp_index()),
        index_of_(zone_, flow_graph->current_ssa_temp_index()),
        accesses_(4),
        order_(8),
        body_defs_(16),
        reductions_(1),
        splats_(4) {
    info_.FillWith(nullptr, 0, flow_graph->current_ssa_temp_index());
    index_of_.FillWith(nullptr, 0, flow_graph->current_ssa_temp_index());
  }

  bool Analyze();
  void Transform() override;
  void FixPhiInputs() override;
  bool IsHeader(JoinEntryInstr* join) const override {
    return join == header_;
  }

 private:
  bool Reject(const char* why) {
    TRACE("RayaSimd: int loop B%" Pd " of %s not vectorised: %s\n",
          header_->block_id(), flow_graph_->function().ToCString(), why);
    return false;
  }
  bool InLoop(BlockEntryInstr* block) const { return loop_->Contains(block); }
  bool IsInvariant(Definition* def) const { return !InLoop(def->GetBlock()); }
  bool IsIv(Definition* def) const {
    return def->OriginalDefinition() == iv_;
  }
  static bool IsIntRep(Representation rep) {
    return rep == kUnboxedInt64 || rep == kUnboxedInt32 ||
           rep == kUnboxedUint32;
  }
  IInfo* Info(Definition* def) const {
    if (!def->HasSSATemp() || def->ssa_temp_index() >= info_.length()) {
      return nullptr;
    }
    return info_[def->ssa_temp_index()];
  }
  IInfo* NewInfo(Definition* def) {
    auto* in = new (zone_) IInfo();
    in->def = def;
    info_[def->ssa_temp_index()] = in;
    body_defs_.Add(in);
    return in;
  }
  // An integer operand: computed by the body or a loop-invariant integer.
  bool IsIntOperand(Value* value) const {
    Definition* def = value->definition();
    if (Info(def) != nullptr) return true;
    return IsInvariant(def) && IsIntRep(def->representation());
  }
  Interval OperandInterval(Definition* def) const;
  // i + off / i - off: an index of the loop's accesses.
  Access* IndexOf(Definition* def) const {
    def = def->OriginalDefinition();
    if (!def->HasSSATemp() || def->ssa_temp_index() >= index_of_.length()) {
      return nullptr;
    }
    return index_of_[def->ssa_temp_index()];
  }
  // A typed list's length read in the loop: LoadField(a.length) of an
  // invariant array (possibly through CheckWritable), maybe unboxed. Returns
  // the array, or nullptr.
  Definition* LengthArray(Definition* def) const {
    if (auto* unbox = def->AsUnboxInt64()) def = unbox->value()->definition();
    auto* load = def->AsLoadField();
    if (load == nullptr || !load->slot().IsIdentical(Slot::TypedDataBase_length())) {
      return nullptr;
    }
    Definition* array = load->instance()->definition()->OriginalDefinition();
    return IsInvariant(array) ? array : nullptr;
  }
  bool IsIndexExpression(Definition* def, Definition** offset, bool* negate);
  bool CheckAccess(Definition* array,
                   Value* index,
                   bool index_unboxed,
                   intptr_t index_scale,
                   intptr_t cid,
                   bool is_store);
  bool CheckInstruction(Instruction* instr);
  bool AnalyzeReduction(PhiInstr* phi);
  IntReduction* FindReduction(Instruction* instr) const {
    for (IntReduction* r : reductions_) {
      if (r->step == instr) return r;
    }
    return nullptr;
  }
  void ComputeIntervals();
  bool ComputeWidths();
  void Demand(Definition* def, intptr_t bits) {
    if (IInfo* in = Info(def)) {
      if (bits > in->demand) in->demand = bits;
    }
  }
  intptr_t WidthFor(IInfo* in) const {
    bool u = false;
    intptr_t w = ExactWidth(in->iv, &u);
    if (in->demand < w) w = in->demand;
    if (w < min_width_) w = min_width_;
    return w;
  }
  intptr_t WidthOf(Definition* def) const {
    if (IInfo* in = Info(def)) return in->width;
    return 0;  // an invariant is splatted at the width its use asks for
  }
  bool ExactAt(Definition* def, intptr_t bits, bool* is_unsigned) const {
    return ExactIn(OperandInterval(def), bits, is_unsigned);
  }
  bool CanWidenMul(BinaryIntegerOpInstr* mul,
                   intptr_t width,
                   bool* is_unsigned) const;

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
  Definition* Int64Op(Token::Kind op, Definition* a, Definition* b, bool pre) {
    auto* d = new (zone_) BinaryInt64OpInstr(op, new (zone_) Value(a),
                                             new (zone_) Value(b),
                                             DeoptId::kNone);
    return pre ? InPreheader(d) : Emit(d);
  }
  Definition* AsInt64(Definition* def, bool pre);
  Definition* Lane(RayaIntOp op,
                   intptr_t width,
                   std::initializer_list<Definition*> in,
                   intptr_t imm = 0);
  Definition* Zero();
  IVec* NewVec(intptr_t width) {
    auto* v = new (zone_) IVec();
    v->width = width;
    v->n = vlen_ * width / 128;
    ASSERT(1 <= v->n && v->n <= kMaxParts);
    return v;
  }
  IVec* Splat(Definition* def, intptr_t width);
  IVec* At(Definition* def, intptr_t width);
  IVec* Narrow(IVec* v);
  IVec* Widen(IVec* v, bool is_unsigned);
  Definition* IndexFor(Access* a, intptr_t element);
  void EmitInstruction(Instruction* instr);
  IVec* EmitBinary(BinaryIntegerOpInstr* op, IInfo* in);
  IVec* EmitWideningMul(BinaryIntegerOpInstr* mul,
                        intptr_t width,
                        bool is_unsigned,
                        IVec* acc);
  void EmitReductionStep(IntReduction* r);
  Definition* Limit();

  FlowGraph* flow_graph_;
  Zone* zone_;
  LoopInfo* loop_;
  JoinEntryInstr* header_;
  BlockEntryInstr* preheader_ = nullptr;
  intptr_t pre_ = 0;
  BlockEntryInstr* body_ = nullptr;
  PhiInstr* iv_ = nullptr;
  Definition* start_ = nullptr;
  Definition* bound_ = nullptr;
  bool inclusive_ = false;
  Definition* increment_ = nullptr;
  CheckStackOverflowInstr* check_ = nullptr;
  intptr_t stores_ = 0;
  intptr_t vlen_ = 0;       // elements per vector iteration
  intptr_t min_width_ = 0;  // 128 / vlen_
  ZoneGrowableArray<IInfo*> info_;
  ZoneGrowableArray<Access*> index_of_;
  GrowableArray<Access*> accesses_;
  GrowableArray<BlockEntryInstr*> order_;
  GrowableArray<IInfo*> body_defs_;  // in body order
  GrowableArray<IntReduction*> reductions_;
  GrowableArray<Instruction*> stores_list_;
  GrowableArray<Bound*> bounds_;

  // Transform state.
  Instruction* cursor_ = nullptr;
  PhiInstr* vi_ = nullptr;
  Definition* vi_next_ = nullptr;
  Definition* zero_ = nullptr;
  struct SplatEntry {
    Definition* def;
    intptr_t width;
    IVec* vec;
  };
  GrowableArray<SplatEntry> splats_;
  struct IndexEntry {
    Definition* offset;
    intptr_t element;
    Definition* index;
  };
  GrowableArray<IndexEntry> indices_;
  BlockEntryInstr* vexit_ = nullptr;
  BlockEntryInstr* vbody_end_ = nullptr;
};

Interval IntLoopVectorizer::OperandInterval(Definition* def) const {
  if (IInfo* in = Info(def)) return in->iv;
  Definition* orig = def->OriginalDefinition();
  if (orig->IsConstant() && orig->AsConstant()->value().IsInteger()) {
    const int64_t v = Integer::Cast(orig->AsConstant()->value()).Value();
    return Interval::Of(v, v);
  }
  Interval iv = Interval::OfRep(def->representation());
  Range* range = def->range();
  if (!Range::IsUnknown(range)) {
    const int64_t lo = Range::ConstantMin(range).ConstantValue();
    const int64_t hi = Range::ConstantMax(range).ConstantValue();
    if (lo <= hi) {
      Interval r = Interval::Of(lo, hi);
      if (r.Within(iv)) iv = r;
    }
  }
  return iv;
}

bool IntLoopVectorizer::IsIndexExpression(Definition* def,
                                          Definition** offset,
                                          bool* negate) {
  auto* op = def->AsBinaryInt64Op();
  if (op == nullptr) return false;
  Definition* l = op->left()->definition();
  Definition* r = op->right()->definition();
  if (op->op_kind() == Token::kADD) {
    if (IsIv(l) && IsInvariant(r)) {
      *offset = r;
    } else if (IsIv(r) && IsInvariant(l)) {
      *offset = l;
    } else {
      return false;
    }
    *negate = false;
    return true;
  }
  if (op->op_kind() == Token::kSUB && IsIv(l) && IsInvariant(r)) {
    *offset = r;
    *negate = true;
    return true;
  }
  return false;
}

bool IntLoopVectorizer::CheckAccess(Definition* array,
                                    Value* index,
                                    bool index_unboxed,
                                    intptr_t index_scale,
                                    intptr_t cid,
                                    bool is_store) {
  intptr_t bytes = 0;
  bool is_unsigned = false;
  if (!IntElement(cid, &bytes, &is_unsigned)) {
    return Reject("access to something other than an integer typed list");
  }
  array = array->OriginalDefinition();  // through CheckWritable
  if (array->representation() != kTagged || !IsInvariant(array)) {
    return Reject("array is not a loop-invariant typed-data object");
  }
  if (!index_unboxed || index_scale != bytes) {
    return Reject("access is not element-indexed");
  }
  Definition* idx = index->definition();
  auto* a = new (zone_) Access();
  a->array = array;
  a->cid = cid;
  a->bytes = bytes;
  a->is_unsigned = is_unsigned;
  a->is_store = is_store;
  if (IsIv(idx)) {
    a->offset = nullptr;
  } else if (Access* ix = IndexOf(idx)) {
    a->offset = ix->offset;
    a->negate = ix->negate;
  } else {
    return Reject("access not at i or i + invariant");
  }
  accesses_.Add(a);
  return true;
}

bool IntLoopVectorizer::CheckInstruction(Instruction* instr) {
  if (instr->IsCheckStackOverflow()) return true;
  if (instr == increment_) return true;
  if (IntReduction* r = FindReduction(instr)) {
    if (Info(r->operand) == nullptr) {
      return Reject("reduction operand not computed by the loop body");
    }
    r->seen = true;
    return true;
  }
  if (auto* check = instr->AsCheckBoundBase()) {
    Definition* idx = check->index()->definition();
    Definition* length = check->length()->definition();
    Definition* array = nullptr;
    if (!IsInvariant(length)) {
      array = LengthArray(length);
      if (array == nullptr) return Reject("bounds check of a length the loop computes");
      length = nullptr;
    }
    if (!(IsIv(idx) || IndexOf(idx) != nullptr)) {
      return Reject("bounds check that isn't at an index i or i + c");
    }
    // The vector loop's limit covers it: length - c for index i + c.
    auto* b = new (zone_) Bound();
    b->length = length;
    b->array = array;
    b->offset = IsIv(idx) ? nullptr : IndexOf(idx)->offset;
    bounds_.Add(b);
    return true;
  }
  if (auto* cw = instr->AsCheckWritable()) {
    // Invariant: it throws on the first iteration or never. The vector body
    // runs a copy before its stores, so a throw happens before any store as
    // in the scalar loop.
    if (!IsInvariant(cw->value()->definition()->OriginalDefinition())) {
      return Reject("CheckWritable of a value the loop computes");
    }
    return true;
  }
  if (auto* def = instr->AsDefinition()) {
    if (LengthArray(def) != nullptr) {
      for (Value* use = def->input_use_list(); use != nullptr;
           use = use->next_use()) {
        Instruction* u = use->instruction();
        if (!(u->IsCheckBoundBase() ||
              (u->AsDefinition() != nullptr &&
               LengthArray(u->AsDefinition()) != nullptr))) {
          return Reject("a length used other than by a bounds check");
        }
      }
      return true;  // only bounds checks read it; the limit covers them
    }
  }
  if (auto* load = instr->AsLoadIndexed()) {
    if (load->IsUntagged()) return Reject("untagged load");
    if (!CheckAccess(load->array()->definition(), load->index(),
                     load->index_unboxed(), load->index_scale(),
                     load->class_id(), /*is_store=*/false)) {
      return false;
    }
    if (!IsIntRep(load->representation())) {
      return Reject("integer load of an unexpected representation");
    }
    IInfo* in = NewInfo(load);
    in->iv = Interval::Full();  // set by ComputeIntervals
    return true;
  }
  if (auto* store = instr->AsStoreIndexed()) {
    if (store->IsUntagged()) return Reject("untagged store");
    if (!CheckAccess(store->array()->definition(), store->index(),
                     store->index_unboxed(), store->index_scale(),
                     store->class_id(), /*is_store=*/true)) {
      return false;
    }
    if (Info(store->value()->definition()) == nullptr) {
      return Reject("stored value is not computed by the loop body");
    }
    stores_++;
    return true;
  }
  if (auto* def = instr->AsDefinition()) {
    // An index i + off is only an index: it may feed accesses and checks.
    Definition* offset = nullptr;
    bool negate = false;
    if (IsIndexExpression(def, &offset, &negate)) {
      for (Value* use = def->input_use_list(); use != nullptr;
           use = use->next_use()) {
        Instruction* u = use->instruction();
        const bool as_index =
            (u->IsLoadIndexed() && use->use_index() == 1) ||
            (u->IsStoreIndexed() && use->use_index() == 1) ||
            u->IsCheckBoundBase();
        if (!as_index) return Reject("i + off used as a value");
      }
      auto* a = new (zone_) Access();
      a->offset = offset;
      a->negate = negate;
      index_of_[def->ssa_temp_index()] = a;
      return true;
    }
  }
  if (auto* op = instr->AsBinaryIntegerOp()) {
    if (!(op->IsBinaryInt64Op() || op->IsBinaryInt32Op() ||
          op->IsBinaryUint32Op())) {
      return Reject("integer op of an unsupported representation");
    }
    switch (op->op_kind()) {
      case Token::kADD:
      case Token::kSUB:
      case Token::kMUL:
      case Token::kBIT_AND:
      case Token::kBIT_OR:
      case Token::kBIT_XOR:
        break;
      case Token::kSHL:
      case Token::kSHR:
      case Token::kUSHR: {
        Definition* count = op->right()->definition()->OriginalDefinition();
        if (!count->IsConstant() || !count->AsConstant()->value().IsInteger()) {
          return Reject("shift by a non-constant count");
        }
        const int64_t k = Integer::Cast(count->AsConstant()->value()).Value();
        if (k < 0 || k > 63) return Reject("shift count out of 0..63");
        if (!IsIntOperand(op->left())) return Reject("shift operand");
        NewInfo(op);
        return true;
      }
      default:
        return Reject("integer op");
    }
    if (!IsIntOperand(op->left()) || !IsIntOperand(op->right())) {
      return Reject("integer operands");
    }
    if (Info(op->left()->definition()) == nullptr &&
        Info(op->right()->definition()) == nullptr) {
      return Reject("invariant integer op in the body");
    }
    NewInfo(op);
    return true;
  }
  if (auto* op = instr->AsUnaryInt64Op()) {
    if (op->op_kind() != Token::kNEGATE && op->op_kind() != Token::kBIT_NOT) {
      return Reject("unary integer op");
    }
    if (Info(op->value()->definition()) == nullptr) {
      return Reject("unary integer operand");
    }
    NewInfo(op);
    return true;
  }
  if (auto* conv = instr->AsIntConverter()) {
    if (!IsIntRep(conv->from()) || !IsIntRep(conv->to())) {
      return Reject("integer conversion to or from an address");
    }
    if (Info(conv->value()->definition()) == nullptr) {
      return Reject("conversion of a value the body doesn't compute");
    }
    NewInfo(conv);
    return true;
  }
  return Reject(instr->DebugName());
}

// s = phi(s0, s op x) on int64: op +, s - x, &, |, ^. Integer + is
// associative and commutative modulo 2^64 (and Raya's int wraps modulo
// 2^64), so every order of the partial sums gives the scalar loop's value:
// no pragma needed, unlike doubles.
bool IntLoopVectorizer::AnalyzeReduction(PhiInstr* phi) {
  if (phi->representation() != kUnboxedInt64) {
    return Reject("loop-carried value that is not an int64");
  }
  auto* r = new (zone_) IntReduction();
  r->phi = phi;
  r->init = phi->InputAt(pre_)->definition();
  r->step = phi->InputAt(1 - pre_)->definition();
  if (!InLoop(r->step->GetBlock()) || r->step->GetBlock() == header_) {
    return Reject("reduction shape");
  }
  auto* op = r->step->AsBinaryIntegerOp();
  if (op == nullptr || !(op->IsBinaryInt64Op() || op->IsBinaryInt32Op() ||
                         op->IsBinaryUint32Op())) {
    return Reject("loop-carried int that isn't s op x");
  }
  r->rep = op->representation();
  Definition* l = op->left()->definition();
  Definition* rt = op->right()->definition();
  switch (op->op_kind()) {
    case Token::kADD:
    case Token::kBIT_AND:
    case Token::kBIT_OR:
    case Token::kBIT_XOR:
      if (l == phi && rt != phi) {
        r->operand = rt;
      } else if (rt == phi && l != phi) {
        r->operand = l;
      } else {
        return Reject("reduction step doesn't use s exactly once");
      }
      break;
    case Token::kSUB:
      if (l != phi || rt == phi) return Reject("x - s is not a reduction");
      r->operand = rt;
      break;
    default:
      return Reject("loop-carried int that isn't s + x, s - x, &, | or ^");
  }
  r->op = op->op_kind();
  for (Value* use = phi->input_use_list(); use != nullptr;
       use = use->next_use()) {
    if (InLoop(use->instruction()->GetBlock()) &&
        use->instruction() != r->step) {
      return Reject("reduction value used in the loop body");
    }
  }
  for (Value* use = phi->env_use_list(); use != nullptr;
       use = use->next_use()) {
    if (InLoop(use->instruction()->GetBlock())) {
      return Reject("reduction value in an environment");
    }
  }
  Value* use = r->step->input_use_list();
  if (use == nullptr || use->next_use() != nullptr ||
      use->instruction() != phi || r->step->env_use_list() != nullptr) {
    return Reject("reduction step used other than by its phi");
  }
  reductions_.Add(r);
  return true;
}

// Forward over the body: the exact interval of every value. An op whose
// int64 result could wrap gets the full interval (its lanes are then exact
// only at 64 bits, which is the int64 op's own wrapping result).
void IntLoopVectorizer::ComputeIntervals() {
  for (IInfo* in : body_defs_) {
    Definition* def = in->def;
    if (auto* load = def->AsLoadIndexed()) {
      intptr_t bytes = 0;
      bool u = false;
      IntElement(load->class_id(), &bytes, &u);
      if (bytes == 8) {
        in->iv = Interval::Full();
      } else if (u) {
        in->iv = Interval::Of(0, (int64_t{1} << (8 * bytes)) - 1);
      } else {
        in->iv = Interval::Of(-(int64_t{1} << (8 * bytes - 1)),
                              (int64_t{1} << (8 * bytes - 1)) - 1);
      }
    } else if (auto* conv = def->AsIntConverter()) {
      const Interval a = OperandInterval(conv->value()->definition());
      const Interval to = Interval::OfRep(conv->to());
      // Truncating or reinterpreting conversions keep the value when it fits.
      in->iv = a.Within(to) ? a : to;
    } else if (auto* op = def->AsUnaryInt64Op()) {
      const Interval a = OperandInterval(op->value()->definition());
      if (op->op_kind() == Token::kNEGATE) {
        in->iv = Interval::Checked(-static_cast<__int128>(a.hi),
                                   -static_cast<__int128>(a.lo));
      } else {
        in->iv = Interval::Of(~a.hi, ~a.lo);
      }
    } else if (auto* op = def->AsBinaryIntegerOp()) {
      const Interval a = OperandInterval(op->left()->definition());
      const Interval b = OperandInterval(op->right()->definition());
      Interval r = Interval::Full();
      switch (op->op_kind()) {
        case Token::kADD:
          r = Interval::Checked(static_cast<__int128>(a.lo) + b.lo,
                                static_cast<__int128>(a.hi) + b.hi);
          break;
        case Token::kSUB:
          r = Interval::Checked(static_cast<__int128>(a.lo) - b.hi,
                                static_cast<__int128>(a.hi) - b.lo);
          break;
        case Token::kMUL: {
          const __int128 c[4] = {static_cast<__int128>(a.lo) * b.lo,
                                 static_cast<__int128>(a.lo) * b.hi,
                                 static_cast<__int128>(a.hi) * b.lo,
                                 static_cast<__int128>(a.hi) * b.hi};
          __int128 lo = c[0], hi = c[0];
          for (__int128 x : c) {
            if (x < lo) lo = x;
            if (x > hi) hi = x;
          }
          r = Interval::Checked(lo, hi);
          break;
        }
        case Token::kBIT_AND:
          if (a.lo >= 0 && b.lo >= 0) {
            r = Interval::Of(0, a.hi < b.hi ? a.hi : b.hi);
          } else if (a.lo >= 0) {
            r = Interval::Of(0, a.hi);
          } else if (b.lo >= 0) {
            r = Interval::Of(0, b.hi);
          }
          break;
        case Token::kBIT_OR:
        case Token::kBIT_XOR:
          if (a.lo >= 0 && b.lo >= 0) {
            const uint64_t m = static_cast<uint64_t>(a.hi > b.hi ? a.hi : b.hi);
            uint64_t ones = 0;
            while (ones < m) ones = (ones << 1) | 1;
            r = Interval::Of(0, static_cast<int64_t>(ones));
          }
          break;
        case Token::kSHL: {
          const int64_t k = b.lo;
          r = Interval::Checked(static_cast<__int128>(a.lo) << k,
                                static_cast<__int128>(a.hi) << k);
          break;
        }
        case Token::kSHR: {
          const int64_t k = b.lo;
          r = Interval::Of(a.lo >> k, a.hi >> k);
          break;
        }
        case Token::kUSHR: {
          const int64_t k = b.lo;
          if (a.lo >= 0) {
            r = Interval::Of(a.lo >> k, a.hi >> k);
          } else if (k > 0) {
            r = Interval::Of(0, static_cast<int64_t>(~uint64_t{0} >> k));
          }
          break;
        }
        default:
          UNREACHABLE();
      }
      // A 32-bit op keeps its result in its representation's range.
      const Interval rep = Interval::OfRep(op->representation());
      in->iv = r.Within(rep) ? r : rep;
    }
  }
}

// Whether a * b at [width] lanes can be one widening multiply of
// [width] / 2 lanes (both operands exact there, one signedness).
bool IntLoopVectorizer::CanWidenMul(BinaryIntegerOpInstr* mul,
                                    intptr_t width,
                                    bool* is_unsigned) const {
  if (width <= 8) return false;
  const intptr_t half = width / 2;
  if (half < min_width_) return false;
  Definition* a = mul->left()->definition();
  Definition* b = mul->right()->definition();
  bool ua = false, ub = false;
  if (!ExactAt(a, half, &ua) || !ExactAt(b, half, &ub)) return false;
  if (WidthOf(a) > half || WidthOf(b) > half) return false;
  if (ua && ub) {
    *is_unsigned = true;
    return true;
  }
  // Signed widening multiply: both must fit half-width signed lanes.
  const Interval ia = OperandInterval(a);
  const Interval ib = OperandInterval(b);
  const int64_t lim = int64_t{1} << (half - 1);
  if (ia.lo >= -lim && ia.hi < lim && ib.lo >= -lim && ib.hi < lim) {
    *is_unsigned = false;
    return true;
  }
  return false;
}

// Backward over the body: how many low bits each value's uses need, then the
// lane width it is computed in. A store needs the element's bits, a ring op
// (+ - * & | ^ << negate not) only the bits of its result's lanes (the low w
// bits of a ring op's result depend only on the low w bits of its operands),
// a conversion its result's lanes; a right shift and a reduction need the
// exact value. Each value is then computed at min(demand, the narrowest
// width holding it exactly): narrow lanes where the low bits are all that
// matter or where range analysis proves the value fits.
bool IntLoopVectorizer::ComputeWidths() {
  for (Instruction* instr : stores_list_) {
    auto* store = instr->AsStoreIndexed();
    intptr_t bytes = 0;
    bool u = false;
    IntElement(store->class_id(), &bytes, &u);
    Demand(store->value()->definition(), 8 * bytes);
  }
  for (IntReduction* r : reductions_) Demand(r->operand, 64);
  for (intptr_t i = body_defs_.length() - 1; i >= 0; i--) {
    IInfo* in = body_defs_[i];
    Definition* def = in->def;
    if (in->demand == 0) {
      return Reject("integer value with no vectorisable use");
    }
    in->width = WidthFor(in);
    const intptr_t w = in->width;
    if (auto* conv = def->AsIntConverter()) {
      Demand(conv->value()->definition(), w);
    } else if (auto* op = def->AsUnaryInt64Op()) {
      Demand(op->value()->definition(), w);
    } else if (auto* op = def->AsBinaryIntegerOp()) {
      switch (op->op_kind()) {
        case Token::kSHR:
        case Token::kUSHR:
          Demand(op->left()->definition(), 64);
          break;
        case Token::kSHL:
          Demand(op->left()->definition(), w);
          break;
        default:
          Demand(op->left()->definition(), w);
          Demand(op->right()->definition(), w);
          break;
      }
    }
  }
  // Every value's lanes are now known; check each op can be computed there.
  for (IInfo* in : body_defs_) {
    auto* op = in->def->AsBinaryIntegerOp();
    if (op == nullptr || op->op_kind() != Token::kMUL) continue;
    bool u = false;
    if (in->width == 64 && !CanWidenMul(op, 64, &u)) {
      return Reject("64-bit multiply whose operands aren't proven to fit 32 bits");
    }
  }
  // Dot products: s + a * b with a, b exact bytes.
  for (IntReduction* r : reductions_) {
    if (r->op != Token::kADD && r->op != Token::kSUB) continue;
    auto* mul = r->operand->AsBinaryIntegerOp();
    if (mul == nullptr || mul->op_kind() != Token::kMUL) continue;
    Value* only = mul->input_use_list();
    if (only == nullptr || only->next_use() != nullptr) continue;
    if (vlen_ != 16 || !RayaSimdIntDotUsable()) continue;
    Definition* a = mul->left()->definition();
    Definition* b = mul->right()->definition();
    // Each operand must come as bytes: a byte load or an invariant.
    auto bytes = [&](Definition* d) {
      if (Info(d) == nullptr) return true;
      auto* load = d->AsLoadIndexed();
      intptr_t size = 0;
      bool u = false;
      return load != nullptr && IntElement(load->class_id(), &size, &u) &&
             size == 1;
    };
    if (!bytes(a) || !bytes(b)) continue;
    const Interval ia = OperandInterval(a), ib = OperandInterval(b);
    const bool ua = ia.lo >= 0 && ia.hi <= 255, ub = ib.lo >= 0 && ib.hi <= 255;
    const bool sa = ia.lo >= -128 && ia.hi <= 127,
               sb = ib.lo >= -128 && ib.hi <= 127;
    if (ua && ub) {
      r->dot = true;
      r->dot_unsigned = true;
    } else if (sa && sb) {
      r->dot = true;
      r->dot_unsigned = false;
    }
    if (r->dot) Info(mul)->fused = true;
  }
  // c + a * b, the product used only there: one multiply-accumulate (MLA,
  // or UMLAL/SMLAL when the product widens).
  for (IInfo* in : body_defs_) {
    auto* add = in->def->AsBinaryIntegerOp();
    if (add == nullptr || add->op_kind() != Token::kADD) continue;
    for (intptr_t side = 0; side < 2; side++) {
      Definition* m = side == 0 ? add->right()->definition()
                                : add->left()->definition();
      auto* mul = m->AsBinaryIntegerOp();
      IInfo* mi = Info(m);
      if (mul == nullptr || mi == nullptr || mul->op_kind() != Token::kMUL ||
          mi->fused || mi->width != in->width) {
        continue;
      }
      Value* only = mul->input_use_list();
      if (only == nullptr || only->next_use() != nullptr) continue;
      bool u = false;
#if defined(TARGET_ARCH_ARM64)
      if (in->width <= 32 || CanWidenMul(mul, in->width, &u)) {
        mi->fused = true;
        break;
      }
#else
      USE(u);  // x64: a multiply and an add (no fused lane op)
#endif
    }
  }
  return true;
}

bool IntLoopVectorizer::Analyze() {
  if (header_ == nullptr || loop_->inner() != nullptr) {
    return Reject("not an innermost loop");
  }
  if (header_->InsideTryBlock() || header_->PredecessorCount() != 2) {
    return Reject("header shape");
  }
  pre_ = InLoop(header_->PredecessorAt(0)) ? 1 : 0;
  preheader_ = header_->PredecessorAt(pre_);
  if (InLoop(preheader_) || !InLoop(header_->PredecessorAt(1 - pre_)) ||
      !preheader_->last_instruction()->IsGoto()) {
    return Reject("no single preheader");
  }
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
  Definition* tl = test->left()->definition();
  Definition* tr = test->right()->definition();
  if (tl->IsPhi() && tl->GetBlock() == header_ &&
      (test->kind() == Token::kLT || test->kind() == Token::kLTE)) {
    iv_ = tl->AsPhi();
    bound_ = tr;
    inclusive_ = test->kind() == Token::kLTE;
  } else if (tr->IsPhi() && tr->GetBlock() == header_ &&
             (test->kind() == Token::kGT || test->kind() == Token::kGTE)) {
    iv_ = tr->AsPhi();
    bound_ = tl;
    inclusive_ = test->kind() == Token::kGTE;
  } else {
    return Reject("loop test is not i < n");
  }
  if (iv_->representation() != kUnboxedInt64) {
    return Reject("induction variable is not an int64 phi");
  }
  if (!IsInvariant(bound_)) return Reject("loop bound is not invariant");
  start_ = iv_->InputAt(pre_)->definition();
  increment_ = iv_->InputAt(1 - pre_)->definition();
  auto* add = increment_->AsBinaryInt64Op();
  if (add == nullptr || add->op_kind() != Token::kADD) {
    return Reject("induction step is not i + 1");
  }
  Definition* one = add->left()->definition() == iv_
                        ? add->right()->definition()
                        : (add->right()->definition() == iv_
                               ? add->left()->definition()
                               : nullptr);
  if (one == nullptr || !one->IsConstant() ||
      !one->AsConstant()->value().IsInteger() ||
      Integer::Cast(one->AsConstant()->value()).Value() != 1) {
    return Reject("induction step is not i + 1");
  }
  for (Value* use = increment_->input_use_list(); use != nullptr;
       use = use->next_use()) {
    if (use->instruction() != iv_) return Reject("i + 1 used in the body");
  }
  body_ = branch->true_successor();
  if (!InLoop(body_) || InLoop(branch->false_successor())) {
    return Reject("loop test doesn't exit on false");
  }
  // Every other header phi is a reduction.
  for (PhiInstr* phi : *header_->phis()) {
    if (!phi->is_alive() || phi == iv_) continue;
    if (!AnalyzeReduction(phi)) return false;
  }
  // The body: a chain of blocks ending with the back edge (no ifs).
  BlockEntryInstr* block = body_;
  while (true) {
    if (!InLoop(block)) return Reject("block outside the loop");
    if (block != body_ && block->PredecessorCount() != 1) {
      return Reject("body block with several predecessors");
    }
    order_.Add(block);
    for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
      Instruction* instr = it.Current();
      if (instr == block->last_instruction()) break;
      if (!CheckInstruction(instr)) return false;
      if (instr->IsStoreIndexed()) stores_list_.Add(instr);
    }
    auto* go = block->last_instruction()->AsGoto();
    if (go == nullptr) return Reject("if in the loop body");
    if (go->successor() == header_) break;
    block = go->successor();
  }
  for (IntReduction* r : reductions_) {
    if (!r->seen) return Reject("reduction step outside the loop body");
  }
  intptr_t loop_blocks = 0;
  for (BlockIterator b = flow_graph_->reverse_postorder_iterator(); !b.Done();
       b.Advance()) {
    if (InLoop(b.Current())) loop_blocks++;
  }
  if (loop_blocks != order_.length() + 1) return Reject("unvisited blocks");
  // No value computed in the loop is used after it (reductions excepted:
  // their phi is), nor by an environment.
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
  }
  if (stores_ == 0 && reductions_.is_empty()) {
    return Reject("no stores and no reductions");
  }
  if (accesses_.is_empty()) return Reject("no typed-data accesses");
  // Accesses: no element type mixes with another at one array, and a
  // stored array is read and written at one index only, so lanes never see
  // another iteration's element. Two distinct array definitions of one
  // element type could be the same object: if either is stored and their
  // indices differ, refuse (a store to b[i] and a read of a[i + 1] with
  // a == b is a loop-carried dependence).
  intptr_t min_bytes = 8;
  for (Access* a : accesses_) {
    if (a->negate && a->offset != nullptr) {
      return Reject("access at i - invariant");
    }
    if (a->bytes < min_bytes) min_bytes = a->bytes;
  }
  for (intptr_t i = 0; i < accesses_.length(); i++) {
    for (intptr_t j = i + 1; j < accesses_.length(); j++) {
      Access* a = accesses_[i];
      Access* b = accesses_[j];
      if (!a->is_store && !b->is_store) continue;
      if (a->cid != b->cid) continue;  // distinct classes: distinct objects
      if (a->offset == b->offset) continue;  // same index: same lanes
      return Reject("a stored array may alias another access at another index");
    }
  }
  vlen_ = 16 / min_bytes;
  if (vlen_ < 4) vlen_ = 4;
  min_width_ = 128 / vlen_;
#if defined(TARGET_ARCH_X64)
  // SSE has no byte multiply or byte shifts: compute bytes in 16-bit lanes
  // (loads, stores and dot products still move bytes).
  if (min_width_ < 16) min_width_ = 16;
#endif
  ComputeIntervals();
  if (!ComputeWidths()) return false;
  TRACE("RayaSimd: vectorising int loop B%" Pd " of %s (%" Pd " blocks, %" Pd
        " accesses, %" Pd " stores, %" Pd " reductions, %" Pd
        " elements per iteration)\n",
        header_->block_id(), flow_graph_->function().ToCString(),
        order_.length(), accesses_.length(), stores_, reductions_.length(),
        vlen_);
  return true;
}

// ---------------------------------------------------------------------------
// Transform.

Definition* IntLoopVectorizer::AsInt64(Definition* def, bool pre) {
  // (A tagged value is unboxed by SelectRepresentations_Final.)
  if (def->representation() == kUnboxedInt64 ||
      def->representation() == kTagged) {
    return def;
  }
  auto* conv = new (zone_) IntConverterInstr(def->representation(),
                                             kUnboxedInt64, new (zone_) Value(def));
  return pre ? InPreheader(conv) : Emit(conv);
}

Definition* IntLoopVectorizer::Lane(RayaIntOp op,
                                    intptr_t width,
                                    std::initializer_list<Definition*> in,
                                    intptr_t imm) {
  SimdOpInstr::Kind kind = SimdOpInstr::kIllegalSimdOp;
  switch (op) {
    case RayaIntOp::kNeg:
    case RayaIntOp::kNot:
    case RayaIntOp::kShl:
    case RayaIntOp::kUShr:
    case RayaIntOp::kSShr:
    case RayaIntOp::kUExtLo:
    case RayaIntOp::kUExtHi:
    case RayaIntOp::kSExtLo:
    case RayaIntOp::kSExtHi:
    case RayaIntOp::kUAddPairs:
    case RayaIntOp::kSAddPairs:
      kind = SimdOpInstr::kRayaIntUnary;
      break;
    case RayaIntOp::kUAccPairs:
    case RayaIntOp::kSAccPairs:
      kind = SimdOpInstr::kRayaIntAccumulate2;
      break;
    case RayaIntOp::kMla:
    case RayaIntOp::kUMlalLo:
    case RayaIntOp::kUMlalHi:
    case RayaIntOp::kSMlalLo:
    case RayaIntOp::kSMlalHi:
    case RayaIntOp::kUDot:
    case RayaIntOp::kSDot:
      kind = SimdOpInstr::kRayaIntAccumulate3;
      break;
    case RayaIntOp::kReduceAdd:
    case RayaIntOp::kReduceAnd:
    case RayaIntOp::kReduceOr:
    case RayaIntOp::kReduceXor:
      kind = SimdOpInstr::kRayaIntReduce;
      break;
    default:
      kind = SimdOpInstr::kRayaIntBinary;
      break;
  }
  return Emit(SimdOpInstr::CreateRaya(zone_, kind, in,
                                      RayaIntMask::Encode(op, width, imm)));
}

Definition* IntLoopVectorizer::Zero() {
  if (zero_ == nullptr) {
    zero_ = InPreheader(
        SimdOpInstr::CreateRaya(zone_, SimdOpInstr::kRayaIntZero, {}));
  }
  return zero_;
}

// An invariant at [width] lanes: DUP of its low bits, once, in the
// preheader.
IVec* IntLoopVectorizer::Splat(Definition* def, intptr_t width) {
  for (const SplatEntry& e : splats_) {
    if (e.def == def && e.width == width) return e.vec;
  }
  Definition* x = AsInt64(def, /*pre=*/true);
  Definition* s = InPreheader(SimdOpInstr::CreateRaya(
      zone_, SimdOpInstr::kRayaIntSplat, {x},
      RayaIntMask::Encode(RayaIntOp::kAdd, width)));
  IVec* v = NewVec(width);
  for (intptr_t k = 0; k < v->n; k++) v->p[k] = s;
  splats_.Add({def, width, v});
  return v;
}

// Truncate to half-width lanes: the low half of every lane (exact for the
// low bits, which is all a narrower use reads).
IVec* IntLoopVectorizer::Narrow(IVec* v) {
  IVec* r = NewVec(v->width / 2);
  for (intptr_t k = 0; k < r->n; k++) {
    r->p[k] = Lane(RayaIntOp::kNarrowPair, r->width,
                   {v->p[2 * k], v->p[2 * k + 1]});
  }
  return r;
}

// Extend to double-width lanes (the value must be exact at v->width).
IVec* IntLoopVectorizer::Widen(IVec* v, bool is_unsigned) {
  IVec* r = NewVec(v->width * 2);
  for (intptr_t k = 0; k < v->n; k++) {
    r->p[2 * k] = Lane(is_unsigned ? RayaIntOp::kUExtLo : RayaIntOp::kSExtLo,
                       v->width, {v->p[k]});
    r->p[2 * k + 1] =
        Lane(is_unsigned ? RayaIntOp::kUExtHi : RayaIntOp::kSExtHi, v->width,
             {v->p[k]});
  }
  return r;
}

static intptr_t WidthSlot(intptr_t width) {
  return width == 8 ? 0 : width == 16 ? 1 : width == 32 ? 2 : 3;
}

// [def] in lanes of [width]: narrowed (low bits) or widened (exact values)
// from the width it was computed at; invariants are splatted.
IVec* IntLoopVectorizer::At(Definition* def, intptr_t width) {
  IInfo* in = Info(def);
  if (in == nullptr) return Splat(def, width);
  if (in->at[WidthSlot(width)] != nullptr) return in->at[WidthSlot(width)];
  IVec* v = in->at[WidthSlot(in->width)];
  ASSERT(v != nullptr);
  intptr_t w = v->width;
  while (w > width) {
    v = Narrow(v);
    w = v->width;
    in->at[WidthSlot(w)] = v;
  }
  if (w < width) {
    bool u = false;
    const bool exact = ExactIn(in->iv, w, &u);
    RELEASE_ASSERT(exact);
    while (w < width) {
      v = Widen(v, u);
      w = v->width;
      in->at[WidthSlot(w)] = v;
    }
  }
  return v;
}

// The index of element [element] of the vector of access [a]: vi + off + e.
Definition* IntLoopVectorizer::IndexFor(Access* a, intptr_t element) {
  for (const IndexEntry& e : indices_) {
    if (e.offset == a->offset && e.element == element) return e.index;
  }
  Definition* base = vi_;
  if (a->offset != nullptr) {
    base = nullptr;
    for (const IndexEntry& e : indices_) {
      if (e.offset == a->offset && e.element == 0) base = e.index;
    }
    if (base == nullptr) {
      base = Int64Op(Token::kADD, vi_, AsInt64(a->offset, /*pre=*/true),
                     /*pre=*/false);
      indices_.Add({a->offset, 0, base});
    }
  }
  Definition* idx = base;
  if (element != 0) {
    idx = Int64Op(Token::kADD, base, Int(element), /*pre=*/false);
  }
  indices_.Add({a->offset, element, idx});
  return idx;
}

IVec* IntLoopVectorizer::EmitWideningMul(BinaryIntegerOpInstr* mul,
                                         intptr_t width,
                                         bool is_unsigned,
                                         IVec* acc) {
  const intptr_t half = width / 2;
  IVec* a = At(mul->left()->definition(), half);
  IVec* b = At(mul->right()->definition(), half);
  IVec* r = NewVec(width);
  for (intptr_t k = 0; k < a->n; k++) {
    if (acc != nullptr) {
      r->p[2 * k] = Lane(is_unsigned ? RayaIntOp::kUMlalLo : RayaIntOp::kSMlalLo,
                         half, {acc->p[2 * k], a->p[k], b->p[k]});
      r->p[2 * k + 1] =
          Lane(is_unsigned ? RayaIntOp::kUMlalHi : RayaIntOp::kSMlalHi, half,
               {acc->p[2 * k + 1], a->p[k], b->p[k]});
    } else {
      r->p[2 * k] = Lane(is_unsigned ? RayaIntOp::kUMulLo : RayaIntOp::kSMulLo,
                         half, {a->p[k], b->p[k]});
      r->p[2 * k + 1] =
          Lane(is_unsigned ? RayaIntOp::kUMulHi : RayaIntOp::kSMulHi, half,
               {a->p[k], b->p[k]});
    }
  }
  return r;
}

IVec* IntLoopVectorizer::EmitBinary(BinaryIntegerOpInstr* op, IInfo* in) {
  const intptr_t w = in->width;
  Definition* left = op->left()->definition();
  Definition* right = op->right()->definition();
  switch (op->op_kind()) {
    case Token::kSHL: {
      const int64_t k = OperandInterval(right).lo;
      IVec* a = At(left, w);
      IVec* r = NewVec(w);
      for (intptr_t i = 0; i < r->n; i++) {
        r->p[i] = k == 0 ? a->p[i]
                  : k >= w ? Zero()
                           : Lane(RayaIntOp::kShl, w, {a->p[i]}, k);
      }
      return r;
    }
    case Token::kSHR:
    case Token::kUSHR: {
      // Exact operand; shifted at the operand's own width (64 for >>> of a
      // value that may be negative).
      const int64_t k = OperandInterval(right).lo;
      const Interval ia = OperandInterval(left);
      bool u = false;
      intptr_t sw = ExactWidth(ia, &u);
      if (sw < min_width_) sw = min_width_;
      if (op->op_kind() == Token::kUSHR && ia.lo < 0) sw = 64;
      IVec* a = At(left, sw);
      const bool logical = op->op_kind() == Token::kUSHR || ia.lo >= 0;
      IVec* r = NewVec(sw);
      for (intptr_t i = 0; i < r->n; i++) {
        if (k == 0) {
          r->p[i] = a->p[i];
        } else if (k >= sw) {
          // Every bit shifted out: 0, or the sign for an arithmetic shift.
          r->p[i] = logical ? Zero()
                            : Lane(RayaIntOp::kSShr, sw, {a->p[i]}, sw);
        } else {
          r->p[i] = Lane(logical ? RayaIntOp::kUShr : RayaIntOp::kSShr, sw,
                         {a->p[i]}, k);
        }
      }
      // Raya (SP-037 fix): back to the lane width the plan gave this value
      // (WidthFor: its exact width, or fewer bits when its uses need fewer).
      // Its uses were checked at that width: a multiply of x >>> 32 is a
      // widening multiply of 32-bit lanes, not a 64-bit lane multiply. The
      // low bits are exact, which is all a narrower use reads.
      while (r->width > w && r->width > min_width_) r = Narrow(r);
      return r;
    }
    case Token::kMUL: {
      bool u = false;
      if (CanWidenMul(op, w, &u)) return EmitWideningMul(op, w, u, nullptr);
      IVec* a = At(left, w);
      IVec* b = At(right, w);
      IVec* r = NewVec(w);
      for (intptr_t i = 0; i < r->n; i++) {
        r->p[i] = Lane(RayaIntOp::kMul, w, {a->p[i], b->p[i]});
      }
      return r;
    }
    case Token::kADD: {
      // c + a * b (the product used only here): multiply-accumulate.
      for (intptr_t side = 0; side < 2; side++) {
        Definition* m = side == 0 ? right : left;
        Definition* c = side == 0 ? left : right;
        auto* mul = m->AsBinaryIntegerOp();
        IInfo* mi = Info(m);
        if (mul == nullptr || mi == nullptr || mul->op_kind() != Token::kMUL ||
            mul->input_use_list() == nullptr ||
            mul->input_use_list()->next_use() != nullptr ||
            mi->width != w || !mi->fused) {
          continue;
        }
        IVec* acc = At(c, w);
        bool u = false;
        if (CanWidenMul(mul, w, &u)) return EmitWideningMul(mul, w, u, acc);
        IVec* a = At(mul->left()->definition(), w);
        IVec* b = At(mul->right()->definition(), w);
        IVec* r = NewVec(w);
        for (intptr_t i = 0; i < r->n; i++) {
          r->p[i] = Lane(RayaIntOp::kMla, w, {acc->p[i], a->p[i], b->p[i]});
        }
        return r;
      }
      // a + b.half (b exact at half width): one widening add.
      if (w >= 16) {
        for (intptr_t side = 0; side < 2; side++) {
          Definition* n = side == 0 ? right : left;
          Definition* c = side == 0 ? left : right;
          bool u = false;
          if (Info(n) == nullptr || WidthOf(n) > w / 2 ||
              w / 2 < min_width_ || !ExactAt(n, w / 2, &u)) {
            continue;
          }
          IVec* acc = At(c, w);
          IVec* b = At(n, w / 2);
          IVec* r = NewVec(w);
          for (intptr_t k = 0; k < b->n; k++) {
            r->p[2 * k] = Lane(u ? RayaIntOp::kUAddWLo : RayaIntOp::kSAddWLo,
                               w / 2, {acc->p[2 * k], b->p[k]});
            r->p[2 * k + 1] =
                Lane(u ? RayaIntOp::kUAddWHi : RayaIntOp::kSAddWHi, w / 2,
                     {acc->p[2 * k + 1], b->p[k]});
          }
          return r;
        }
      }
      FALL_THROUGH;
    }
    case Token::kSUB:
    case Token::kBIT_AND:
    case Token::kBIT_OR:
    case Token::kBIT_XOR: {
      RayaIntOp lop = RayaIntOp::kAdd;
      switch (op->op_kind()) {
        case Token::kADD:
          lop = RayaIntOp::kAdd;
          break;
        case Token::kSUB:
          lop = RayaIntOp::kSub;
          break;
        case Token::kBIT_AND:
          lop = RayaIntOp::kAnd;
          break;
        case Token::kBIT_OR:
          lop = RayaIntOp::kOr;
          break;
        default:
          lop = RayaIntOp::kXor;
          break;
      }
      IVec* a = At(left, w);
      IVec* b = At(right, w);
      IVec* r = NewVec(w);
      for (intptr_t i = 0; i < r->n; i++) {
        r->p[i] = Lane(lop, w, {a->p[i], b->p[i]});
      }
      return r;
    }
    default:
      UNREACHABLE();
      return nullptr;
  }
}

void IntLoopVectorizer::EmitInstruction(Instruction* instr) {
  if (instr->IsCheckStackOverflow() || instr->IsCheckBoundBase() ||
      instr == increment_) {
    return;
  }
  if (auto* cw = instr->AsCheckWritable()) {
    EmitEffect(new (zone_) CheckWritableInstr(
        new (zone_) Value(cw->value()->definition()->OriginalDefinition()),
        cw->deopt_id(), cw->source(), cw->kind()));
    return;
  }
  if (auto* def = instr->AsDefinition()) {
    if (IndexOf(def) != nullptr) return;  // made per access by IndexFor
    if (LengthArray(def) != nullptr) return;  // read by bounds checks only
  }
  if (IntReduction* r = FindReduction(instr)) {
    EmitReductionStep(r);
    return;
  }
  if (auto* load = instr->AsLoadIndexed()) {
    intptr_t bytes = 0;
    bool u = false;
    IntElement(load->class_id(), &bytes, &u);
    Access a;
    a.array = load->array()->definition();
    Definition* idx = load->index()->definition();
    a.offset = IsIv(idx) ? nullptr : IndexOf(idx)->offset;
    IVec* v = NewVec(8 * bytes);
    const intptr_t per = 16 / bytes;
    for (intptr_t k = 0; k < v->n; k++) {
      v->p[k] = Emit(new (zone_) LoadIndexedInstr(
          new (zone_) Value(a.array), new (zone_) Value(IndexFor(&a, k * per)),
          /*index_unboxed=*/true, /*index_scale=*/bytes,
          kTypedDataInt32x4ArrayCid, kAlignedAccess, DeoptId::kNone,
          load->source()));
    }
    IInfo* in = Info(load);
    in->at[WidthSlot(v->width)] = v;
    // Its own width is the element's; At() converts for each use.
    in->width = v->width;
    return;
  }
  if (auto* store = instr->AsStoreIndexed()) {
    intptr_t bytes = 0;
    bool u = false;
    IntElement(store->class_id(), &bytes, &u);
    Access a;
    a.array = store->array()->definition();
    Definition* idx = store->index()->definition();
    a.offset = IsIv(idx) ? nullptr : IndexOf(idx)->offset;
    IVec* v = At(store->value()->definition(), 8 * bytes);
    const intptr_t per = 16 / bytes;
    for (intptr_t k = 0; k < v->n; k++) {
      EmitEffect(new (zone_) StoreIndexedInstr(
          new (zone_) Value(a.array), new (zone_) Value(IndexFor(&a, k * per)),
          new (zone_) Value(v->p[k]), kNoStoreBarrier, /*index_unboxed=*/true,
          /*index_scale=*/bytes, kTypedDataInt32x4ArrayCid, kAlignedAccess,
          DeoptId::kNone, store->source()));
    }
    return;
  }
  IInfo* in = Info(instr->AsDefinition());
  ASSERT(in != nullptr);
  if (in->fused) return;  // emitted by its use
  IVec* v = nullptr;
  if (auto* conv = instr->AsIntConverter()) {
    // Value-preserving on the low bits: the lanes are the operand's.
    v = At(conv->value()->definition(), in->width);
  } else if (auto* op = instr->AsUnaryInt64Op()) {
    IVec* a = At(op->value()->definition(), in->width);
    v = NewVec(in->width);
    for (intptr_t k = 0; k < v->n; k++) {
      v->p[k] = Lane(op->op_kind() == Token::kNEGATE ? RayaIntOp::kNeg
                                                     : RayaIntOp::kNot,
                     in->width, {a->p[k]});
    }
  } else if (auto* op = instr->AsBinaryIntegerOp()) {
    v = EmitBinary(op, in);
  } else {
    UNREACHABLE();
  }
  in->width = v->width;
  in->at[WidthSlot(v->width)] = v;
}

// acc (2 x 64 lanes) += every element of x, exactly: pairwise widening adds
// (and adds of whole registers while the partial sums provably fit) down to
// 32-bit lanes, then one widening pairwise accumulate into the 64-bit
// accumulator. A dot product is one UDOT/SDOT per 16 byte pairs into a
// zeroed 4 x 32 vector (each lane at most 4 * 255 * 255), then the same
// accumulate. & | ^ combine 64-bit lanes.
void IntLoopVectorizer::EmitReductionStep(IntReduction* r) {
  Definition* acc = r->acc;
  if (r->op == Token::kBIT_AND || r->op == Token::kBIT_OR ||
      r->op == Token::kBIT_XOR) {
    IVec* x = At(r->operand, 64);
    const RayaIntOp lop = r->op == Token::kBIT_AND ? RayaIntOp::kAnd
                          : r->op == Token::kBIT_OR ? RayaIntOp::kOr
                                                    : RayaIntOp::kXor;
    for (intptr_t k = 0; k < x->n; k++) acc = Lane(lop, 64, {acc, x->p[k]});
    r->next = acc;
    return;
  }
  IVec* x = nullptr;
  bool u = false;
  uint64_t bound = 0;  // the magnitude bound of one lane of x
  if (r->dot) {
    auto* mul = r->operand->AsBinaryIntegerOp();
    IVec* a = At(mul->left()->definition(), 8);
    IVec* b = At(mul->right()->definition(), 8);
    x = NewVec(32);
    x->n = a->n;
    for (intptr_t k = 0; k < a->n; k++) {
      x->p[k] = Lane(r->dot_unsigned ? RayaIntOp::kUDot : RayaIntOp::kSDot, 8,
                     {Zero(), a->p[k], b->p[k]});
    }
    u = r->dot_unsigned;
    bound = r->dot_unsigned ? 4 * 255 * 255 : 4 * 128 * 128;
  } else {
    IInfo* in = Info(r->operand);
    const intptr_t w = in->width;
    const bool exact = ExactIn(in->iv, w, &u);
    RELEASE_ASSERT(exact);
    x = At(r->operand, w);
    bound = in->iv.Magnitude();
  }
  // Fits [b] in lanes of [w]?
  auto fits = [&](uint64_t b, intptr_t w) {
    if (w >= 64) return true;
    return u ? b < (uint64_t{1} << w) : b < (uint64_t{1} << (w - 1));
  };
  intptr_t w = x->width;
  intptr_t n = x->n;
  Definition* p[kMaxParts];
  for (intptr_t k = 0; k < n; k++) p[k] = x->p[k];
  while (w < 32) {
    for (intptr_t k = 0; k < n; k++) {
      p[k] = Lane(u ? RayaIntOp::kUAddPairs : RayaIntOp::kSAddPairs, w, {p[k]});
    }
    bound *= 2;
    w *= 2;
    while (n > 1 && fits(2 * bound, w)) {
      for (intptr_t k = 0; k < n / 2; k++) {
        p[k] = Lane(RayaIntOp::kAdd, w, {p[2 * k], p[2 * k + 1]});
      }
      n /= 2;
      bound *= 2;
    }
  }
  if (w == 32) {
    while (n > 1 && fits(2 * bound, 32)) {
      for (intptr_t k = 0; k < n / 2; k++) {
        p[k] = Lane(RayaIntOp::kAdd, 32, {p[2 * k], p[2 * k + 1]});
      }
      n /= 2;
      bound *= 2;
    }
    for (intptr_t k = 0; k < n; k++) {
      acc = Lane(u ? RayaIntOp::kUAccPairs : RayaIntOp::kSAccPairs, 32,
                 {acc, p[k]});
    }
  } else {
    // 64-bit lanes add modulo 2^64, as the scalar loop does.
    for (intptr_t k = 0; k < n; k++) acc = Lane(RayaIntOp::kAdd, 64, {acc, p[k]});
  }
  r->next = acc;
}

// The vector loop runs while vi < limit, so vi + V - 1 is a valid index of
// every access: limit = min(n (+ 1), length(a) - off(a) for every access)
// - (V - 1). It runs no iteration (limit = start) if start < 0, if
// start + off < 0 for an access, or if an offset is outside +-2^61 (no
// arithmetic below can then wrap); the scalar loop then meets any
// out-of-range index, and throws, exactly where it did before.
Definition* IntLoopVectorizer::Limit() {
  Definition* m = bound_;
  if (inclusive_) m = Int64Op(Token::kADD, m, Int(1), /*pre=*/true);
  Definition* bad = Int64Op(Token::kSHR, start_, Int(63), /*pre=*/true);
  GrowableArray<Definition*> guarded;
  // An offset c: bad if start + c < 0 or c is outside [-2^61, 2^61).
  auto guard = [&](Definition* offset) {
    for (Definition* g : guarded) {
      if (g == offset) return;
    }
    guarded.Add(offset);
    Definition* off = AsInt64(offset, /*pre=*/true);
    Definition* first = Int64Op(Token::kADD, start_, off, /*pre=*/true);
    bad = Int64Op(Token::kBIT_OR, bad,
                  Int64Op(Token::kSHR, first, Int(63), /*pre=*/true),
                  /*pre=*/true);
    // (off + 2^61) >>> 62 is 0 exactly when -2^61 <= off < 2^61.
    Definition* t =
        Int64Op(Token::kADD, off, Int(int64_t{1} << 61), /*pre=*/true);
    t = Int64Op(Token::kUSHR, t, Int(62), /*pre=*/true);
    t = Int64Op(Token::kSUB, Int(0), t, /*pre=*/true);
    bad = Int64Op(Token::kBIT_OR, bad,
                  Int64Op(Token::kSHR, t, Int(63), /*pre=*/true),
                  /*pre=*/true);
  };
  // room = length - c for every (array, c) accessed and every bounds check.
  struct Room {
    Definition* array;   // or nullptr: [length] is given
    Definition* length;  // invariant
    Definition* offset;
  };
  GrowableArray<Room> rooms;
  for (Access* a : accesses_) rooms.Add({a->array, nullptr, a->offset});
  for (Bound* b : bounds_) rooms.Add({b->array, b->length, b->offset});
  for (intptr_t i = 0; i < rooms.length(); i++) {
    const Room& r = rooms[i];
    bool dup = false;
    for (intptr_t j = 0; j < i; j++) {
      dup = dup || (rooms[j].array == r.array && rooms[j].length == r.length &&
                    rooms[j].offset == r.offset);
    }
    if (dup) continue;
    Definition* length = r.length;
    if (length == nullptr) {
      length = InPreheader(new (zone_) LoadFieldInstr(
          new (zone_) Value(r.array), Slot::TypedDataBase_length(),
          InnerPointerAccess::kNotUntagged, header_->source()));
    } else {
      length = AsInt64(length, /*pre=*/true);
    }
    Definition* room = length;
    if (r.offset != nullptr) {
      guard(r.offset);
      room = Int64Op(Token::kSUB, length, AsInt64(r.offset, /*pre=*/true),
                     /*pre=*/true);
    }
    m = InPreheader(new (zone_) MathMinMaxInstr(
        MethodRecognizer::kMathMin, new (zone_) Value(m),
        new (zone_) Value(room), DeoptId::kNone, kUnboxedInt64));
  }
  Definition* limit = Int64Op(Token::kSUB, m, Int(vlen_ - 1), /*pre=*/true);
  // limit += (start - limit) & bad: exactly start when bad is all ones.
  Definition* d = Int64Op(Token::kSUB, start_, limit, /*pre=*/true);
  Definition* t = Int64Op(Token::kBIT_AND, d, bad, /*pre=*/true);
  return Int64Op(Token::kADD, limit, t, /*pre=*/true);
}

void IntLoopVectorizer::Transform() {
  Definition* limit = Limit();
  const intptr_t try_index = preheader_->try_index();
  auto* vheader = new (zone_) JoinEntryInstr(flow_graph_->allocate_block_id(),
                                             try_index, DeoptId::kNone);
  auto* vbody = new (zone_) TargetEntryInstr(flow_graph_->allocate_block_id(),
                                             try_index, DeoptId::kNone);
  auto* vexit = new (zone_) TargetEntryInstr(flow_graph_->allocate_block_id(),
                                             try_index, DeoptId::kNone);
  preheader_->last_instruction()->AsGoto()->set_successor(vheader);

  vi_ = new (zone_) PhiInstr(vheader, 2);
  flow_graph_->AllocateSSAIndex(vi_);
  vi_->mark_alive();
  vi_->set_representation(kUnboxedInt64);
  vi_->SetInputAt(0, new (zone_) Value(start_));
  start_->AddInputUse(vi_->InputAt(0));
  vheader->InsertPhi(vi_);

  // Each reduction: one 2 x 64 accumulator starting at the op's identity.
  for (IntReduction* r : reductions_) {
    if (r->op == Token::kBIT_AND) {
      Definition* ones = Int(-1);
      r->identity = InPreheader(SimdOpInstr::CreateRaya(
          zone_, SimdOpInstr::kRayaIntSplat, {ones},
          RayaIntMask::Encode(RayaIntOp::kAdd, 64)));
    } else {
      r->identity = Zero();
    }
    auto* phi = new (zone_) PhiInstr(vheader, 2);
    flow_graph_->AllocateSSAIndex(phi);
    phi->mark_alive();
    phi->set_representation(kUnboxedInt32x4);
    phi->SetInputAt(0, new (zone_) Value(r->identity));
    r->identity->AddInputUse(phi->InputAt(0));
    vheader->InsertPhi(phi);
    r->acc = phi;
  }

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

  cursor_ = vbody;
  for (BlockEntryInstr* block : order_) {
    for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
      Instruction* instr = it.Current();
      if (instr == block->last_instruction()) break;
      EmitInstruction(instr);
    }
  }
  Definition* next = Int64Op(Token::kADD, vi_, Int(vlen_), /*pre=*/false);
  vi_->SetInputAt(1, new (zone_) Value(next));
  next->AddInputUse(vi_->InputAt(1));
  vi_next_ = next;
  for (IntReduction* r : reductions_) {
    r->acc->SetInputAt(1, new (zone_) Value(r->next));
    r->next->AddInputUse(r->acc->InputAt(1));
  }
  vbody_end_ = vbody;
  auto* back = new (zone_) GotoInstr(vheader, DeoptId::kNone);
  cursor_->AppendInstruction(back);
  vbody->set_last_instruction(back);

  // The scalar loop starts where the vector loop stopped, each reduction
  // from s0 combined with its accumulator's lanes.
  cursor_ = vexit;
  for (IntReduction* r : reductions_) {
    RayaIntOp red = RayaIntOp::kReduceAdd;
    if (r->op == Token::kBIT_AND) red = RayaIntOp::kReduceAnd;
    if (r->op == Token::kBIT_OR) red = RayaIntOp::kReduceOr;
    if (r->op == Token::kBIT_XOR) red = RayaIntOp::kReduceXor;
    Definition* total = Lane(red, 64, {r->acc});
    Definition* init = r->init;
    Token::Kind combine = r->op;  // s0 - total for s - x
    r->result = Int64Op(combine, AsInt64(init, false), total, /*pre=*/false);
    if (r->rep != kUnboxedInt64) {
      // The scalar step keeps s as an int32 / uint32: wrap the same way.
      Definition* narrow = Emit(new (zone_) IntConverterInstr(
          kUnboxedInt64, r->rep, new (zone_) Value(r->result)));
      r->result = Emit(new (zone_) IntConverterInstr(
          r->rep, kUnboxedInt64, new (zone_) Value(narrow)));
      if (r->phi->representation() != kUnboxedInt64) {
        r->result = narrow;
      }
    }
    Value* input = r->phi->InputAt(pre_);
    input->RemoveFromUseList();
    Value* from_vector = new (zone_) Value(r->result);
    r->phi->SetInputAt(pre_, from_vector);
    r->result->AddInputUse(from_vector);
  }
  auto* to_scalar = new (zone_) GotoInstr(header_, DeoptId::kNone);
  cursor_->AppendInstruction(to_scalar);
  vexit->set_last_instruction(to_scalar);
  vexit_ = vexit;
  Value* input = iv_->InputAt(pre_);
  input->RemoveFromUseList();
  Value* from_vector = new (zone_) Value(vi_);
  iv_->SetInputAt(pre_, from_vector);
  vi_->AddInputUse(from_vector);
}

void SetPhiInputs(PhiInstr* phi,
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

void IntLoopVectorizer::FixPhiInputs() {
  SetPhiInputs(vi_, preheader_, start_, vi_next_);
  SetPhiInputs(iv_, vexit_, vi_, increment_);
  for (IntReduction* r : reductions_) {
    SetPhiInputs(r->acc, preheader_, r->identity, r->next);
    SetPhiInputs(r->phi, vexit_, r->result, r->step);
  }
}

}  // namespace

RayaLoopTransform* RayaAnalyzeIntLoop(FlowGraph* flow_graph, LoopInfo* loop) {
  if (!FLAG_raya_simd_int_vectorize) return nullptr;
  auto* v = new (flow_graph->zone()) IntLoopVectorizer(flow_graph, loop);
  return v->Analyze() ? v : nullptr;
}

bool RayaApplyLoopTransforms(FlowGraph* flow_graph,
                             const GrowableArray<RayaLoopTransform*>& todo) {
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
    for (RayaLoopTransform* v : todo) header = header || v->IsHeader(join);
    if (header) continue;
    auto* jp = new JoinPreds();
    jp->join = join;
    for (intptr_t i = 0; i < join->PredecessorCount(); i++) {
      jp->preds.Add(join->PredecessorAt(i));
    }
    joins.Add(jp);
  }
  for (RayaLoopTransform* v : todo) v->Transform();
  flow_graph->DiscoverBlocks();
  for (RayaLoopTransform* v : todo) v->FixPhiInputs();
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

bool RayaVectorizeIntLoops(FlowGraph* flow_graph) {
  const LoopHierarchy& loops = flow_graph->GetLoopHierarchy();
  GrowableArray<RayaLoopTransform*> todo;
  for (BlockEntryInstr* header : loops.headers()) {
    if (RayaLoopTransform* t = RayaAnalyzeIntLoop(flow_graph, header->loop_info())) {
      todo.Add(t);
    }
  }
  return RayaApplyLoopTransforms(flow_graph, todo);
}

#endif  // defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)

}  // namespace dart
