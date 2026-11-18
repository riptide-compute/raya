// Raya (SP-006): bounds-check elimination by loop versioning and check
// combining (AOT). Raya is SplitClub's fork of the Dart SDK; see
// RAYA_PATCHES.md and raya_checks.h.

#include "vm/compiler/backend/raya_checks.h"

#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/il_serializer.h"
#include "vm/compiler/backend/loops.h"
#include "vm/compiler/backend/range_analysis.h"
#include "vm/compiler/compiler_state.h"
#include "vm/datastream.h"
#include "vm/flags.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_loop_versioning,
            true,
            "Raya: clone loops behind a bounds guard and drop the checks the "
            "guard proves (AOT).");
DEFINE_FLAG(bool,
            raya_check_combining,
            true,
            "Raya: replace bounds checks on base+c indices in one block by "
            "one guard with an exact slow path (AOT).");
DEFINE_FLAG(bool, trace_raya_checks, false, "Raya: trace SP-006.");
DEFINE_FLAG(int,
            raya_small_loop_max_trips,
            64,
            "Raya: an innermost call-free loop with at most this many "
            "(constant) iterations has no interrupt check of its own; 0 "
            "disables (AOT).");
DEFINE_FLAG(int,
            raya_loop_versioning_max_size,
            2000,
            "Raya: most instructions cloned by loop versioning per function.");
DEFINE_FLAG(int,
            raya_loop_versioning_max_loops,
            4,
            "Raya: most loops versioned per function.");

namespace {

// Magnitude limits that keep every guard computation free of int64
// wrap-around: |coefficient| <= 2^20, |constant| <= 2^40, |symbol| <= 2^40
// (checked at run time when the range doesn't prove it), at most 4 symbols.
constexpr int64_t kMaxCoeff = static_cast<int64_t>(1) << 20;
constexpr int64_t kMaxConst = static_cast<int64_t>(1) << 40;
constexpr int64_t kMaxSymbol = static_cast<int64_t>(1) << 40;
constexpr intptr_t kMaxTerms = 4;
constexpr intptr_t kMaxDepth = 16;

#define TRACE(...)                                                             \
  do {                                                                         \
    if (FLAG_trace_raya_checks) THR_Print(__VA_ARGS__);                          \
  } while (0)

// constant + sum(coeff[i] * def[i]), defs defined before the versioned loop.
struct Affine {
  int64_t constant = 0;
  intptr_t count = 0;
  Definition* defs[kMaxTerms] = {};
  int64_t coeffs[kMaxTerms] = {};

  static bool Constant(int64_t c, Affine* out) {
    if (c > kMaxConst || c < -kMaxConst) return false;
    *out = Affine();
    out->constant = c;
    return true;
  }
  static Affine Symbol(Definition* def) {
    Affine a;
    a.count = 1;
    a.defs[0] = def;
    a.coeffs[0] = 1;
    return a;
  }
  bool IsConstant() const { return count == 0; }

  static bool Add(const Affine& x, const Affine& y, Affine* out) {
    Affine r = x;
    r.constant = x.constant + y.constant;
    if (r.constant > kMaxConst || r.constant < -kMaxConst) return false;
    for (intptr_t i = 0; i < y.count; i++) {
      intptr_t j = 0;
      while (j < r.count && r.defs[j] != y.defs[i]) j++;
      if (j == r.count) {
        if (r.count == kMaxTerms) return false;
        r.defs[j] = y.defs[i];
        r.coeffs[j] = 0;
        r.count++;
      }
      r.coeffs[j] += y.coeffs[i];
      if (r.coeffs[j] > kMaxCoeff || r.coeffs[j] < -kMaxCoeff) return false;
    }
    // Drop zero terms.
    intptr_t k = 0;
    for (intptr_t i = 0; i < r.count; i++) {
      if (r.coeffs[i] != 0) {
        r.defs[k] = r.defs[i];
        r.coeffs[k] = r.coeffs[i];
        k++;
      }
    }
    r.count = k;
    *out = r;
    return true;
  }
  static bool Scale(const Affine& x, int64_t k, Affine* out) {
    if (k > kMaxCoeff || k < -kMaxCoeff) return false;
    Affine r;
    r.constant = x.constant * k;  // |x| <= 2^40, |k| <= 2^20: no overflow.
    if (r.constant > kMaxConst || r.constant < -kMaxConst) return false;
    if (k == 0) {
      *out = r;
      return true;
    }
    r.count = x.count;
    for (intptr_t i = 0; i < x.count; i++) {
      r.defs[i] = x.defs[i];
      r.coeffs[i] = x.coeffs[i] * k;
      if (r.coeffs[i] > kMaxCoeff || r.coeffs[i] < -kMaxCoeff) return false;
    }
    *out = r;
    return true;
  }
  static bool Sub(const Affine& x, const Affine& y, Affine* out) {
    Affine neg;
    return Scale(y, -1, &neg) && Add(x, neg, out);
  }
  // Same symbolic part (constants may differ).
  bool SameTerms(const Affine& other) const {
    if (count != other.count) return false;
    for (intptr_t i = 0; i < count; i++) {
      intptr_t j = 0;
      while (j < other.count && other.defs[j] != defs[i]) j++;
      if (j == other.count || other.coeffs[j] != coeffs[i]) return false;
    }
    return true;
  }
  void PrintTo(BaseTextBuffer* f) const {
    f->Printf("%" Pd64, constant);
    for (intptr_t i = 0; i < count; i++) {
      f->Printf(" + %" Pd64 "*v%" Pd, coeffs[i], defs[i]->ssa_temp_index());
    }
  }
};

struct Interval {
  Affine lo;
  Affine hi;
};

static bool ConstantInterval(int64_t lo, int64_t hi, Interval* out) {
  return Affine::Constant(lo, &out->lo) && Affine::Constant(hi, &out->hi);
}

static bool IsIntegerConstant(Definition* def, int64_t* value) {
  if (auto c = def->AsConstant()) {
    if (c->value().IsInteger()) {
      *value = Integer::Cast(c->value()).Value();
      return true;
    }
  }
  return false;
}

static intptr_t ConstantTripCount(LoopInfo* loop);

// Computes bounds of index values for the checks of one candidate loop.
class BoundsAnalyzer : public ValueObject {
 public:
  BoundsAnalyzer(LoopInfo* loop, BlockEntryInstr* preheader)
      : loop_(loop), preheader_(preheader) {}

  // Bounds of [def] at [pos] (an instruction in the loop that uses it).
  bool Bound(Definition* def, Instruction* pos, Interval* out, intptr_t depth) {
    if (depth > kMaxDepth) return false;
    def = def->OriginalDefinitionIgnoreBoxingAndConstraints();
    int64_t c = 0;
    if (IsIntegerConstant(def, &c)) {
      return ConstantInterval(c, c, out);
    }
    BlockEntryInstr* block = def->GetBlock();
    if (block == nullptr) return false;
    if (!loop_->Contains(block)) {
      // Defined before the loop: a symbol. It must be available at the end
      // of the preheader and be a non-nullable int.
      if (!preheader_->IsDominatedBy(block)) return false;
      if (!IsUsableSymbol(def)) return false;
      // A constant range is a better bound than a symbol.
      if (ConstantRange(def, out)) return true;
      out->lo = Affine::Symbol(def);
      out->hi = Affine::Symbol(def);
      return true;
    }
    LoopInfo* inner = block->loop_info();
    if (inner != nullptr && inner->IsIn(loop_)) {
      InductionVar* induc = inner->LookupInduction(def);
      if (InductionVar::IsInvariant(induc)) {
        if (induc->mult() == 0) {
          return ConstantInterval(induc->offset(), induc->offset(), out);
        }
        if (induc->def() != def &&
            InvariantBound(induc, pos, out, depth + 1)) {
          return true;
        }
      } else if (InductionVar::IsLinear(induc)) {
        if (LinearBound(inner, induc, pos, out, depth + 1)) return true;
        if (ConstantTripBound(inner, induc, pos, out, depth + 1)) return true;
      }
    }
    if (auto op = def->AsBinaryIntegerOp()) {
      if (BinaryBound(op, pos, out, depth + 1)) return true;
    }
    // A value loaded inside the loop (an element of a Uint8List, say) has a
    // constant range, but a guard built on it usually can't hold (an index
    // table into a smaller list); check combining handles those per block.
    if (def->IsLoadIndexed() || def->IsLoadField() || def->IsLoadStaticField()) {
      return false;
    }
    return ConstantRange(def, out);
  }

 private:
  static bool IsUsableSymbol(Definition* def) {
    const Representation rep = def->representation();
    if (rep == kUnboxedInt64 || rep == kUnboxedInt32 || rep == kUnboxedUint32) {
      return true;
    }
    if (rep == kTagged) {
      CompileType* type = def->Type();
      return !type->is_nullable() && type->IsInt();
    }
    return false;
  }

  static bool ConstantRange(Definition* def, Interval* out) {
    Range* range = def->range();
    if (range == nullptr) return false;
    const int64_t lo = Range::ConstantMin(range).ConstantValue();
    const int64_t hi = Range::ConstantMax(range).ConstantValue();
    return lo <= hi && ConstantInterval(lo, hi, out);
  }

  // offset + mult * def
  bool InvariantBound(InductionVar* x,
                      Instruction* pos,
                      Interval* out,
                      intptr_t depth) {
    ASSERT(InductionVar::IsInvariant(x));
    if (x->mult() == 0) {
      return ConstantInterval(x->offset(), x->offset(), out);
    }
    Interval d;
    if (!Bound(x->def(), pos, &d, depth)) return false;
    Affine off;
    if (!Affine::Constant(x->offset(), &off)) return false;
    Affine lo, hi;
    if (x->mult() >= 0) {
      if (!Affine::Scale(d.lo, x->mult(), &lo)) return false;
      if (!Affine::Scale(d.hi, x->mult(), &hi)) return false;
    } else {
      if (!Affine::Scale(d.hi, x->mult(), &lo)) return false;
      if (!Affine::Scale(d.lo, x->mult(), &hi)) return false;
    }
    return Affine::Add(lo, off, &out->lo) && Affine::Add(hi, off, &out->hi);
  }

  // x = initial + stride * k in [inner], k the iteration count. The loop's
  // control c = c0 + k runs while c < limit, so at [pos] (under the loop's
  // exit test) k <= limit - 1 - c0.
  bool LinearBound(LoopInfo* inner,
                   InductionVar* x,
                   Instruction* pos,
                   Interval* out,
                   intptr_t depth) {
    int64_t stride = 0;
    if (!InductionVar::IsLinear(x, &stride)) return false;
    InductionVar* control = inner->control();
    int64_t control_stride = 0;
    if (!InductionVar::IsLinear(control, &control_stride) ||
        control_stride != 1) {
      return false;
    }
    if (!inner->Contains(pos->GetBlock())) return false;
    BranchInstr* exit_test = inner->header()->last_instruction()->AsBranch();
    if (exit_test == nullptr) return false;
    InductionVar* limit = nullptr;
    for (auto bound : control->bounds()) {
      if (bound.branch_ == exit_test && pos->IsDominatedBy(bound.branch_)) {
        limit = bound.limit_;
        break;
      }
    }
    if (limit == nullptr || !InductionVar::IsInvariant(limit)) return false;
    // The iteration count bound K = limit - 1 - c0 (max over entries).
    Interval lim, c0, init;
    if (!InvariantBound(limit, pos, &lim, depth)) return false;
    if (!InvariantBound(control->initial(), pos, &c0, depth)) return false;
    if (!InvariantBound(x->initial(), pos, &init, depth)) return false;
    Affine one, k_hi, span;
    if (!Affine::Constant(1, &one)) return false;
    if (!Affine::Sub(lim.hi, one, &k_hi)) return false;
    if (!Affine::Sub(k_hi, c0.lo, &k_hi)) return false;
    if (!Affine::Scale(k_hi, stride, &span)) return false;
    if (stride >= 0) {
      out->lo = init.lo;
      return Affine::Add(init.hi, span, &out->hi);
    } else {
      out->hi = init.hi;
      return Affine::Add(init.lo, span, &out->lo);
    }
  }

  // x = initial + stride * k in a loop with a constant trip count T (any
  // constant step, e.g. `for (p = 0; p < 24; p += 4)`): k <= T - 1 under
  // the loop's exit test.
  bool ConstantTripBound(LoopInfo* inner,
                         InductionVar* x,
                         Instruction* pos,
                         Interval* out,
                         intptr_t depth) {
    int64_t stride = 0;
    if (!InductionVar::IsLinear(x, &stride)) return false;
    if (!inner->Contains(pos->GetBlock())) return false;
    BranchInstr* exit_test = inner->header()->last_instruction()->AsBranch();
    if (exit_test == nullptr || !pos->IsDominatedBy(exit_test)) return false;
    if (stride > kMaxCoeff || stride < -kMaxCoeff) return false;
    const intptr_t trips = ConstantTripCount(inner);
    if (trips <= 0) return false;  // A body that never runs needs no guard.
    Interval init;
    if (!InvariantBound(x->initial(), pos, &init, depth)) return false;
    Affine span;
    if (!Affine::Constant(stride * (trips - 1), &span)) return false;
    if (stride >= 0) {
      out->lo = init.lo;
      return Affine::Add(init.hi, span, &out->hi);
    }
    out->hi = init.hi;
    return Affine::Add(init.lo, span, &out->lo);
  }

  bool BinaryBound(BinaryIntegerOpInstr* op,
                   Instruction* pos,
                   Interval* out,
                   intptr_t depth) {
    Definition* left = op->left()->definition();
    Definition* right = op->right()->definition();
    int64_t c = 0;
    switch (op->op_kind()) {
      case Token::kADD: {
        Interval a, b;
        return Bound(left, pos, &a, depth) && Bound(right, pos, &b, depth) &&
               Affine::Add(a.lo, b.lo, &out->lo) &&
               Affine::Add(a.hi, b.hi, &out->hi);
      }
      case Token::kSUB: {
        Interval a, b;
        return Bound(left, pos, &a, depth) && Bound(right, pos, &b, depth) &&
               Affine::Sub(a.lo, b.hi, &out->lo) &&
               Affine::Sub(a.hi, b.lo, &out->hi);
      }
      case Token::kMUL:
      case Token::kSHL: {
        Definition* other = left;
        if (!IsIntegerConstant(right->OriginalDefinitionIgnoreBoxingAndConstraints(), &c)) {
          if (op->op_kind() == Token::kSHL ||
              !IsIntegerConstant(
                  left->OriginalDefinitionIgnoreBoxingAndConstraints(), &c)) {
            return false;
          }
          other = right;
        }
        if (op->op_kind() == Token::kSHL) {
          if (c < 0 || c > 20) return false;
          c = static_cast<int64_t>(1) << c;
        }
        Interval a;
        if (!Bound(other, pos, &a, depth)) return false;
        if (c >= 0) {
          return Affine::Scale(a.lo, c, &out->lo) &&
                 Affine::Scale(a.hi, c, &out->hi);
        }
        return Affine::Scale(a.hi, c, &out->lo) &&
               Affine::Scale(a.lo, c, &out->hi);
      }
      case Token::kBIT_AND: {
        // x & m is in [0, m] for m >= 0, whatever x is.
        if (IsIntegerConstant(
                right->OriginalDefinitionIgnoreBoxingAndConstraints(), &c) ||
            IsIntegerConstant(
                left->OriginalDefinitionIgnoreBoxingAndConstraints(), &c)) {
          if (c >= 0) return ConstantInterval(0, c, out);
        }
        return false;
      }
      default:
        return false;
    }
  }

  LoopInfo* loop_;
  BlockEntryInstr* preheader_;
};

// One bounds condition of a guard: 0 <= lo and hi < length.
struct CheckBounds {
  Instruction* check;
  Definition* length;  // Defined before the loop.
  Interval index;
};

// Emits int64 arithmetic for the guard at the end of a block.
class GuardBuilder : public ValueObject {
 public:
  GuardBuilder(FlowGraph* flow_graph, Instruction* before)
      : flow_graph_(flow_graph), before_(before), terms_(4), symbols_(4) {}

  // Adds the condition [value] >= 0.
  void AddNonNegative(Definition* value) { terms_.Add(value); }

  // Adds 0 <= index.lo and index.hi < length.
  void AddCheck(Definition* length, const Interval& index) {
    if (!(index.lo.IsConstant() && index.lo.constant >= 0)) {
      AddNonNegative(Emit(index.lo));
    }
    // length - hi - 1 >= 0
    Affine one;
    Affine::Constant(1, &one);
    Affine hi1;
    Affine::Add(index.hi, one, &hi1);  // |constant| < 2^40 + 1: safe.
    Definition* len = AsInt64(length);
    Definition* hi_def = Emit(hi1, /*allow_large_constant=*/true);
    AddNonNegative(Op(Token::kSUB, len, hi_def));
  }

  // The combined condition: the OR of every term is >= 0 iff every term is.
  ConditionInstr* Build() {
    // Symbols whose range doesn't prove |s| <= 2^40 get run-time checks.
    for (Definition* s : symbols_) {
      Range* range = s->range();
      const bool small =
          range != nullptr &&
          Range::ConstantMin(range).ConstantValue() >= -kMaxSymbol &&
          Range::ConstantMax(range).ConstantValue() <= kMaxSymbol;
      if (small) continue;
      Definition* v = AsInt64(s);
      AddNonNegative(Op(Token::kADD, v, Const(kMaxSymbol)));
      AddNonNegative(Op(Token::kSUB, Const(kMaxSymbol), v));
    }
    if (terms_.is_empty()) return nullptr;
    Definition* acc = terms_[0];
    for (intptr_t i = 1; i < terms_.length(); i++) {
      acc = Op(Token::kBIT_OR, acc, terms_[i]);
    }
    return new RelationalOpInstr(InstructionSource(), Token::kGTE,
                                 new Value(acc), new Value(Const(0)),
                                 kUnboxedInt64, DeoptId::kNone);
  }

  bool has_terms() const { return !terms_.is_empty() || !symbols_.is_empty(); }

 private:
  Definition* Const(int64_t value) {
    return flow_graph_->GetConstant(
        Integer::ZoneHandle(flow_graph_->zone(), Integer::New(value, Heap::kOld)),
        kUnboxedInt64);
  }

  Definition* Insert(Definition* def) {
    flow_graph_->InsertBefore(before_, def, nullptr, FlowGraph::kValue);
    def->set_range(Range::Full(kUnboxedInt64));
    return def;
  }

  Definition* Op(Token::Kind kind, Definition* left, Definition* right) {
    return Insert(new BinaryInt64OpInstr(kind, new Value(left),
                                         new Value(right), DeoptId::kNone));
  }

  Definition* AsInt64(Definition* def) {
    switch (def->representation()) {
      case kUnboxedInt64:
        return def;
      case kTagged:
        return Insert(UnboxInstr::Create(kUnboxedInt64, new Value(def),
                                         DeoptId::kNone,
                                         UnboxInstr::ValueMode::kHasValidType));
      case kUnboxedInt32:
      case kUnboxedUint32:
        return Insert(new IntConverterInstr(def->representation(),
                                            kUnboxedInt64, new Value(def)));
      default:
        UNREACHABLE();
        return nullptr;
    }
  }

  Definition* Emit(const Affine& a, bool allow_large_constant = false) {
    Definition* result = nullptr;
    for (intptr_t i = 0; i < a.count; i++) {
      Definition* s = a.defs[i];
      bool seen = false;
      for (Definition* t : symbols_) seen = seen || (t == s);
      if (!seen) symbols_.Add(s);
      Definition* term = AsInt64(s);
      const int64_t coeff = a.coeffs[i];
      if (coeff != 1) {
        term = Op(Token::kMUL, term, Const(coeff));
      }
      result = (result == nullptr) ? term : Op(Token::kADD, result, term);
    }
    if (result == nullptr) return Const(a.constant);
    if (a.constant != 0) result = Op(Token::kADD, result, Const(a.constant));
    return result;
  }

  FlowGraph* flow_graph_;
  Instruction* before_;
  GrowableArray<Definition*> terms_;
  GrowableArray<Definition*> symbols_;
};

static bool IsRealBoundsCheck(Instruction* instr) {
  auto check = instr->AsGenericCheckBound();
  return check != nullptr && !check->IsPhantom();
}

// Instructions loop versioning may clone (no calls, no environments).
static bool IsClonable(Instruction* instr) {
  switch (instr->tag()) {
    case Instruction::kTargetEntry:
    case Instruction::kJoinEntry:
    case Instruction::kGoto:
    case Instruction::kBranch:
    case Instruction::kDartReturn:
    case Instruction::kStrictCompare:
    case Instruction::kEqualityCompare:
    case Instruction::kRelationalOp:
    case Instruction::kTestInt:
    case Instruction::kTestCids:
    case Instruction::kTestRange:
    case Instruction::kIfThenElse:
    case Instruction::kLoadIndexed:
    case Instruction::kStoreIndexed:
    case Instruction::kLoadField:
    case Instruction::kLoadUntagged:
    case Instruction::kCalculateElementAddress:
    case Instruction::kLoadClassId:
    case Instruction::kBooleanNegate:
    case Instruction::kBoolToInt:
    case Instruction::kIntToBool:
    case Instruction::kBinarySmiOp:
    case Instruction::kBinaryInt32Op:
    case Instruction::kBinaryInt64Op:
    case Instruction::kBinaryUint32Op:
    case Instruction::kUnarySmiOp:
    case Instruction::kUnaryInt64Op:
    case Instruction::kUnaryUint32Op:
    case Instruction::kBinaryDoubleOp:
    case Instruction::kUnaryDoubleOp:
    case Instruction::kDoubleTestOp:
    case Instruction::kMathMinMax:
    case Instruction::kInvokeMathCFunction:
    case Instruction::kTruncDivMod:
    case Instruction::kExtractNthOutput:
    case Instruction::kHashDoubleOp:
    case Instruction::kHashIntegerOp:
    case Instruction::kCheckStackOverflow:
    case Instruction::kSmiToDouble:
    case Instruction::kInt32ToDouble:
    case Instruction::kInt64ToDouble:
    case Instruction::kDoubleToInteger:
    case Instruction::kDoubleToSmi:
    case Instruction::kDoubleToFloat:
    case Instruction::kFloatToDouble:
    case Instruction::kFloatCompare:
    case Instruction::kBoxInt64:
    case Instruction::kUnboxInt64:
    case Instruction::kBoxUint32:
    case Instruction::kUnboxUint32:
    case Instruction::kBoxInt32:
    case Instruction::kUnboxInt32:
    case Instruction::kBoxSmallInt:
    case Instruction::kBox:
    case Instruction::kUnbox:
    case Instruction::kUnboxLane:
    case Instruction::kBoxLanes:
    case Instruction::kIntConverter:
    case Instruction::kBitCast:
    case Instruction::kSimdOp:
    case Instruction::kGenericCheckBound:
    case Instruction::kRedefinition:
    // Value-class instances (raya:value, StructList elements) are still
    // allocated here; allocation sinking removes them later.
    case Instruction::kAllocateObject:
    case Instruction::kStoreField:
    // Checks that throw: the copy throws exactly as the original does.
    case Instruction::kCheckWritable:
    case Instruction::kCheckNull:
      return true;
    default:
      return false;
  }
}

struct ExitEdge {
  BlockEntryInstr* from = nullptr;
  BlockEntryInstr* to = nullptr;
};

class LoopVersioner : public ValueObject {
 public:
  explicit LoopVersioner(FlowGraph* flow_graph)
      : flow_graph_(flow_graph), zone_(flow_graph->zone()), slow_headers_(4) {}

  bool Run() {
    bool changed = false;
    intptr_t budget = FLAG_raya_loop_versioning_max_size;
    for (intptr_t n = 0; n < FLAG_raya_loop_versioning_max_loops; n++) {
      flow_graph_->ResetLoopHierarchy();
      const LoopHierarchy& loops = flow_graph_->GetLoopHierarchy();
      loops.ComputeInduction();
      bool versioned = false;
      // Outer loops first: one guard for a whole loop nest.
      intptr_t max_depth = 0;
      for (BlockEntryInstr* header : loops.headers()) {
        max_depth = Utils::Maximum(max_depth, header->loop_info()->NestingDepth());
      }
      for (intptr_t depth = 1; depth <= max_depth && !versioned; depth++) {
        for (BlockEntryInstr* header : loops.headers()) {
          LoopInfo* loop = header->loop_info();
          if (loop->NestingDepth() != depth || IsInSlowLoop(loop)) continue;
          if (TryVersion(loop, &budget)) {
            versioned = changed = true;
            break;
          }
        }
      }
      if (!versioned) break;
    }
    if (changed) flow_graph_->ResetLoopHierarchy();
    return changed;
  }

 private:
  bool IsInSlowLoop(LoopInfo* loop) {
    for (BlockEntryInstr* header : slow_headers_) {
      LoopInfo* slow = header->loop_info();
      if (slow != nullptr && slow->Contains(loop->header())) return true;
    }
    return false;
  }

  bool TryVersion(LoopInfo* loop, intptr_t* budget) {
    JoinEntryInstr* header = loop->header()->AsJoinEntry();
    if (header == nullptr) return false;
    // The preheader: the only predecessor from outside, ending in a Goto.
    BlockEntryInstr* preheader = nullptr;
    for (intptr_t i = 0; i < header->PredecessorCount(); i++) {
      BlockEntryInstr* pred = header->PredecessorAt(i);
      if (loop->Contains(pred)) continue;
      if (preheader != nullptr) return false;
      preheader = pred;
    }
    if (preheader == nullptr || !preheader->last_instruction()->IsGoto()) {
      return false;
    }
    if (preheader->InsideTryBlock()) return false;

    // Collect blocks, the single exit, and check that everything is clonable.
    GrowableArray<BlockEntryInstr*> blocks(8);
    ExitEdge exit;
    intptr_t size = 0;
    for (BlockEntryInstr* block : flow_graph_->reverse_postorder()) {
      if (!loop->Contains(block)) continue;
      if (block->InsideTryBlock()) return false;
      if (!(block->IsJoinEntry() || block->IsTargetEntry())) return false;
      if (block->IsJoinEntry() && block->AsJoinEntry()->IsTryEntry()) {
        return false;
      }
      blocks.Add(block);
      for (Instruction* instr : block->instructions()) {
        if (!IsClonable(instr) || instr->env() != nullptr) {
          TRACE("raya-checks: loop B%" Pd " not cloned: %s\n",
                header->block_id(), instr->ToCString());
          return false;
        }
        size++;
      }
      if (auto join = block->AsJoinEntry()) {
        if (join->phis() != nullptr) size += join->phis()->length();
      }
      Instruction* last = block->last_instruction();
      for (intptr_t i = 0; i < last->SuccessorCount(); i++) {
        BlockEntryInstr* succ = last->SuccessorAt(i);
        if (loop->Contains(succ)) continue;
        if (exit.from != nullptr) return false;  // More than one exit edge.
        exit.from = block;
        exit.to = succ;
      }
    }
    if (exit.from == nullptr || !exit.to->IsTargetEntry() ||
        !exit.from->last_instruction()->IsBranch()) {
      return false;
    }
    if (size > *budget) return false;

    // Which checks can the guard cover?
    BoundsAnalyzer analyzer(loop, preheader);
    GrowableArray<CheckBounds> covered(8);
    for (BlockEntryInstr* block : blocks) {
      for (Instruction* instr : block->instructions()) {
        if (!IsRealBoundsCheck(instr)) continue;
        auto check = instr->AsGenericCheckBound();
        Definition* length = LengthBeforeLoop(loop, preheader, check);
        if (length == nullptr) continue;
        CheckBounds cb;
        cb.check = check;
        cb.length = length;
        if (!analyzer.Bound(check->index()->definition(), check, &cb.index,
                            0)) {
          continue;
        }
        // A guard that can never hold is useless.
        if (cb.index.lo.IsConstant() && cb.index.lo.constant < 0) continue;
        if (cb.index.hi.IsConstant()) {
          Range* lr = cb.length->range();
          if (lr != nullptr &&
              Range::ConstantMax(lr).ConstantValue() <= cb.index.hi.constant) {
            continue;
          }
        }
        covered.Add(cb);
      }
    }
    if (covered.is_empty()) return false;

    if (FLAG_trace_raya_checks) {
      THR_Print("raya-checks: versioning loop B%" Pd " (%" Pd
                " instructions), %" Pd " checks covered\n",
                header->block_id(), size, covered.length());
      for (auto& cb : covered) {
        char buffer[512];
        BufferFormatter f(buffer, sizeof(buffer));
        f.Printf("  %s: [", cb.check->ToCString());
        cb.index.lo.PrintTo(&f);
        f.AddString(", ");
        cb.index.hi.PrintTo(&f);
        f.Printf("] < v%" Pd "\n", cb.length->ssa_temp_index());
        THR_Print("%s", buffer);
      }
    }

    *budget -= size;
    Version(loop, header, preheader, &blocks, exit, covered);
    return true;
  }

  // The check's length as a definition available at the end of the
  // preheader: through conversions that stayed in the loop when LICM hoisted
  // the load. Null if the length isn't loop-invariant.
  static Definition* LengthBeforeLoop(LoopInfo* loop,
                                      BlockEntryInstr* preheader,
                                      GenericCheckBoundInstr* check) {
    Definition* length = check->length()->definition();
    for (intptr_t i = 0; i < 4; i++) {
      BlockEntryInstr* block = length->GetBlock();
      if (block == nullptr) return nullptr;
      if (!loop->Contains(block)) {
        if (!preheader->IsDominatedBy(block)) return nullptr;
        const Representation rep = length->representation();
        if (rep == kUnboxedInt64 || rep == kUnboxedInt32 ||
            rep == kUnboxedUint32) {
          return length;
        }
        CompileType* type = length->Type();
        return (rep == kTagged && type->IsInt() && !type->is_nullable())
                   ? length
                   : nullptr;
      }
      if (length->IsUnboxInt64() || length->IsIntConverter() ||
          length->IsRedefinition() || length->IsBoxInt64()) {
        length = length->InputAt(0)->definition();
      } else {
        return nullptr;
      }
    }
    return nullptr;
  }

  // Maps a definition of the original region to its copy (identity outside).
  Definition* Map(Definition* def) {
    if (def->HasSSATemp() && def->ssa_temp_index() < copies_.length() &&
        copies_[def->ssa_temp_index()] != nullptr) {
      return copies_[def->ssa_temp_index()];
    }
    return def;
  }

  void Version(LoopInfo* loop,
               JoinEntryInstr* header,
               BlockEntryInstr* preheader,
               GrowableArray<BlockEntryInstr*>* blocks,
               const ExitEdge& exit,
               const GrowableArray<CheckBounds>& covered) {
    TargetEntryInstr* exit_target = exit.to->AsTargetEntry();
    const intptr_t try_index = header->try_index();

    // 1. Exit normalization: the code after the loop moves into a new join
    //    J, the exit target only jumps to J. Both versions exit into J.
    JoinEntryInstr* exit_join = new (zone_) JoinEntryInstr(
        flow_graph_->allocate_block_id(), try_index, DeoptId::kNone);
    {
      Instruction* first = exit_target->next();
      exit_target->ReplaceAsPredecessorWith(exit_join);
      exit_join->LinkTo(first);
      GotoInstr* jump = new (zone_) GotoInstr(exit_join, DeoptId::kNone);
      exit_target->LinkTo(jump);
      exit_target->set_last_instruction(jump);
    }
    blocks->Add(exit_target);

    // Region membership by block id.
    BitVector* in_region =
        new (zone_) BitVector(zone_, flow_graph_->max_block_id() + 1);
    for (BlockEntryInstr* b : *blocks) in_region->Add(b->block_id());

    // Positions of the covered checks: (block, ordinal).
    GrowableArray<intptr_t> check_block(covered.length());
    GrowableArray<intptr_t> check_ordinal(covered.length());
    for (auto& cb : covered) {
      BlockEntryInstr* b = cb.check->GetBlock();
      intptr_t ordinal = 0;
      for (Instruction* instr : b->instructions()) {
        if (instr == cb.check) break;
        ordinal++;
      }
      check_block.Add(b->block_id());
      check_ordinal.Add(ordinal);
    }

    // Saved predecessor order of the header (phi inputs follow it).
    GrowableArray<BlockEntryInstr*> header_preds(header->PredecessorCount());
    for (intptr_t i = 0; i < header->PredecessorCount(); i++) {
      header_preds.Add(header->PredecessorAt(i));
    }

    // Definitions of the region, and everything else by SSA index.
    GrowableArray<Definition*> region_defs(16);
    GrowableArray<Definition*> defs;
    defs.EnsureLength(flow_graph_->current_ssa_temp_index(), nullptr);
    GrowableArray<BlockEntryInstr*> known_blocks;
    known_blocks.EnsureLength(flow_graph_->max_block_id() + 1, nullptr);
    for (BlockEntryInstr* b : flow_graph_->reverse_postorder()) {
      const bool inside = in_region->Contains(b->block_id());
      if (!inside) known_blocks[b->block_id()] = b;
      auto record = [&](Definition* d) {
        if (!d->HasSSATemp()) return;
        if (inside) {
          region_defs.Add(d);
        } else {
          defs[d->ssa_temp_index()] = d;
        }
      };
      if (auto entry = b->AsBlockEntryWithInitialDefs()) {
        for (Definition* d : *entry->initial_definitions()) record(d);
      }
      if (auto join = b->AsJoinEntry()) {
        for (PhiIterator it(join); !it.Done(); it.Advance()) {
          record(it.Current());
        }
      }
      for (Instruction* instr : b->instructions()) {
        if (auto d = instr->AsDefinition()) record(d);
      }
    }
    known_blocks[exit_join->block_id()] = exit_join;

    // 2. Clone the region through the IL serializer.
    ZoneWriteStream write_stream(zone_, 1024);
    FlowGraphSerializer serializer(&write_stream);
    serializer.WriteBlocks(*blocks);
    ReadStream read_stream(write_stream.buffer(),
                           write_stream.bytes_written());
    FlowGraphDeserializer deserializer(flow_graph_->parsed_function(),
                                       &read_stream);
    deserializer.ReadBlocks(&defs, &known_blocks);

    copies_.Clear();
    copies_.EnsureLength(flow_graph_->current_ssa_temp_index(), nullptr);
    for (Definition* d : region_defs) {
      copies_[d->ssa_temp_index()] = defs[d->ssa_temp_index()];
    }
    // Fresh block ids (original relative order) and SSA indices.
    GrowableArray<BlockEntryInstr*> clone_blocks(blocks->length());
    GrowableArray<BlockEntryInstr*> sorted(blocks->length());
    for (BlockEntryInstr* b : *blocks) sorted.Add(b);
    sorted.Sort([](BlockEntryInstr* const* a, BlockEntryInstr* const* b) {
      return static_cast<int>((*a)->block_id() - (*b)->block_id());
    });
    GrowableArray<BlockEntryInstr*> original_of;  // by new block id
    for (BlockEntryInstr* b : sorted) {
      BlockEntryInstr* copy = known_blocks[b->block_id()];
      ASSERT(copy != nullptr && copy != b);
      copy->set_block_id(flow_graph_->allocate_block_id());
      original_of.EnsureLength(copy->block_id() + 1, nullptr);
      original_of[copy->block_id()] = b;
      clone_blocks.Add(copy);
    }
    for (Definition* d : region_defs) {
      flow_graph_->AllocateSSAIndex(copies_[d->ssa_temp_index()]);
    }
    JoinEntryInstr* clone_header =
        known_blocks[header->block_id()]->AsJoinEntry();

    // 3. The guard at the end of the preheader.
    GotoInstr* old_jump = preheader->last_instruction()->AsGoto();
    GuardBuilder guard(flow_graph_, old_jump);
    for (auto& cb : covered) guard.AddCheck(cb.length, cb.index);
    ConditionInstr* condition = guard.Build();
    ASSERT(condition != nullptr);

    TargetEntryInstr* fast_entry = new (zone_) TargetEntryInstr(
        flow_graph_->allocate_block_id(), try_index, DeoptId::kNone);
    TargetEntryInstr* slow_entry = new (zone_) TargetEntryInstr(
        flow_graph_->allocate_block_id(), try_index, DeoptId::kNone);
    {
      GotoInstr* to_fast = new (zone_) GotoInstr(clone_header, DeoptId::kNone);
      fast_entry->LinkTo(to_fast);
      fast_entry->set_last_instruction(to_fast);
      GotoInstr* to_slow = new (zone_) GotoInstr(header, DeoptId::kNone);
      slow_entry->LinkTo(to_slow);
      slow_entry->set_last_instruction(to_slow);
    }
    BranchInstr* branch = new (zone_) BranchInstr(condition, DeoptId::kNone);
    *branch->true_successor_address() = fast_entry;
    *branch->false_successor_address() = slow_entry;
    Instruction* before_jump = old_jump->previous();
    old_jump->UnuseAllInputs();
    before_jump->LinkTo(branch);
    // Branch inputs are the condition's inputs.
    for (intptr_t i = 0; i < branch->InputCount(); i++) {
      Value* input = branch->InputAt(i);
      input->definition()->AddInputUse(input);
    }
    preheader->set_last_instruction(branch);

    // 4. Remove the covered checks from the fast copy.
    GrowableArray<GenericCheckBoundInstr*> fast_checks(covered.length());
    for (intptr_t i = 0; i < covered.length(); i++) {
      BlockEntryInstr* b = known_blocks[check_block[i]];
      Instruction* instr = b->next();
      for (intptr_t k = 0; k < check_ordinal[i]; k++) instr = instr->next();
      auto check = instr->AsGenericCheckBound();
      RELEASE_ASSERT(check != nullptr);
      fast_checks.Add(check);
    }
    for (GenericCheckBoundInstr* check : fast_checks) {
      check->ReplaceUsesWith(check->index()->definition());
      check->RemoveFromGraph();
    }

    // 5. Rebuild predecessors and dominators, then fix phi input order.
    flow_graph_->DiscoverBlocks();
    GrowableArray<BitVector*> dominance_frontier;
    flow_graph_->ComputeDominators(&dominance_frontier);

    auto logical_pred = [&](BlockEntryInstr* pred) -> BlockEntryInstr* {
      if (pred == fast_entry || pred == slow_entry) return preheader;
      if (pred->block_id() < original_of.length() &&
          original_of[pred->block_id()] != nullptr) {
        return original_of[pred->block_id()];
      }
      return pred;
    };
    ReorderPhiInputs(header, header_preds, logical_pred);
    ReorderPhiInputs(clone_header, header_preds, logical_pred);
    // Other joins of the loop keep their predecessors (all inside the
    // region), but the copies' predecessors are re-sorted by new id.
    for (intptr_t i = 0; i < blocks->length(); i++) {
      JoinEntryInstr* orig = (*blocks)[i]->AsJoinEntry();
      if (orig == nullptr || orig == header) continue;
      JoinEntryInstr* copy = nullptr;
      for (BlockEntryInstr* c : clone_blocks) {
        if (original_of[c->block_id()] == orig) copy = c->AsJoinEntry();
      }
      ASSERT(copy != nullptr);
      GrowableArray<BlockEntryInstr*> preds(orig->PredecessorCount());
      for (intptr_t p = 0; p < orig->PredecessorCount(); p++) {
        preds.Add(orig->PredecessorAt(p));
      }
      ReorderPhiInputs(copy, preds, logical_pred);
    }

    // 6. Values of the loop used after it: a phi in the exit join.
    BitVector* in_clone =
        new (zone_) BitVector(zone_, flow_graph_->max_block_id() + 1);
    for (BlockEntryInstr* b : clone_blocks) in_clone->Add(b->block_id());
    for (Definition* d : region_defs) {
      GrowableArray<Value*> outside_uses(2);
      for (Value* use = d->input_use_list(); use != nullptr;
           use = use->next_use()) {
        BlockEntryInstr* b = use->instruction()->GetBlock();
        if (!in_region->Contains(b->block_id()) &&
            !in_clone->Contains(b->block_id())) {
          outside_uses.Add(use);
        }
      }
      ASSERT(d->env_use_list() == nullptr ||
             d->env_use_list()->instruction()->GetBlock() != nullptr);
      if (outside_uses.is_empty()) continue;
      PhiInstr* phi = new (zone_) PhiInstr(exit_join, 2);
      flow_graph_->AllocateSSAIndex(phi);
      phi->set_representation(d->representation());
      if (d->range() != nullptr) phi->set_range(*d->range());
      phi->UpdateType(*d->Type());
      phi->mark_alive();
      for (intptr_t p = 0; p < 2; p++) {
        BlockEntryInstr* pred = exit_join->PredecessorAt(p);
        Definition* input =
            in_clone->Contains(pred->block_id()) ? Map(d) : d;
        Value* v = new (zone_) Value(input);
        phi->SetInputAt(p, v);
        input->AddInputUse(v);
      }
      exit_join->InsertPhi(phi);
      for (Value* use : outside_uses) use->BindTo(phi);
    }

    slow_headers_.Add(header);
    flow_graph_->ResetLoopHierarchy();
  }

  template <typename F>
  void ReorderPhiInputs(JoinEntryInstr* join,
                        const GrowableArray<BlockEntryInstr*>& saved_preds,
                        F logical_pred) {
    if (join->phis() == nullptr) return;
    const intptr_t n = join->PredecessorCount();
    GrowableArray<intptr_t> source(n);
    for (intptr_t i = 0; i < n; i++) {
      BlockEntryInstr* logical = logical_pred(join->PredecessorAt(i));
      intptr_t index = -1;
      for (intptr_t j = 0; j < saved_preds.length(); j++) {
        if (saved_preds[j] == logical) index = j;
      }
      ASSERT(index >= 0);
      source.Add(index);
    }
    for (PhiIterator it(join); !it.Done(); it.Advance()) {
      PhiInstr* phi = it.Current();
      ASSERT(phi->InputCount() == n);
      GrowableArray<Value*> inputs(n);
      for (intptr_t i = 0; i < n; i++) inputs.Add(phi->InputAt(i));
      for (intptr_t i = 0; i < n; i++) phi->SetInputAt(i, inputs[source[i]]);
    }
  }

  FlowGraph* flow_graph_;
  Zone* zone_;
  GrowableArray<BlockEntryInstr*> slow_headers_;
  GrowableArray<Definition*> copies_;
};

// ---------------------------------------------------------------------------
// Check combining.

// Pure, non-throwing instructions that may sit between combined checks.
static bool IsQuiet(Instruction* instr) {
  switch (instr->tag()) {
    case Instruction::kLoadIndexed:
    case Instruction::kLoadField:
    case Instruction::kLoadUntagged:
    case Instruction::kCalculateElementAddress:
    case Instruction::kBinarySmiOp:
    case Instruction::kBinaryInt32Op:
    case Instruction::kBinaryInt64Op:
    case Instruction::kBinaryUint32Op:
    case Instruction::kUnaryInt64Op:
    case Instruction::kUnaryUint32Op:
    case Instruction::kBinaryDoubleOp:
    case Instruction::kUnaryDoubleOp:
    case Instruction::kDoubleTestOp:
    case Instruction::kMathMinMax:
    case Instruction::kSmiToDouble:
    case Instruction::kInt32ToDouble:
    case Instruction::kInt64ToDouble:
    case Instruction::kDoubleToFloat:
    case Instruction::kFloatToDouble:
    case Instruction::kUnboxInt64:
    case Instruction::kUnboxUint32:
    case Instruction::kUnboxInt32:
    case Instruction::kUnbox:
    case Instruction::kIntConverter:
    case Instruction::kBitCast:
    case Instruction::kSimdOp:
    case Instruction::kUnboxLane:
    case Instruction::kRedefinition:
      return !instr->MayThrow() && !instr->HasUnknownSideEffects() &&
             !instr->CanDeoptimize();
    default:
      return false;
  }
}

// index = base + offset (offset constant).
static void SplitIndex(Definition* index, Definition** base, int64_t* offset) {
  index = index->OriginalDefinitionIgnoreBoxingAndConstraints();
  if (auto op = index->AsBinaryIntegerOp()) {
    int64_t c = 0;
    Definition* right =
        op->right()->definition()->OriginalDefinitionIgnoreBoxingAndConstraints();
    Definition* left =
        op->left()->definition()->OriginalDefinitionIgnoreBoxingAndConstraints();
    if (op->op_kind() == Token::kADD) {
      if (IsIntegerConstant(right, &c) && c >= -kMaxConst && c <= kMaxConst) {
        *base = left;
        *offset = c;
        return;
      }
      if (IsIntegerConstant(left, &c) && c >= -kMaxConst && c <= kMaxConst) {
        *base = right;
        *offset = c;
        return;
      }
    } else if (op->op_kind() == Token::kSUB) {
      if (IsIntegerConstant(right, &c) && c >= -kMaxConst && c <= kMaxConst) {
        *base = left;
        *offset = -c;
        return;
      }
    }
  }
  *base = index;
  *offset = 0;
}

// Links [def] after [last] (the current end of a block being built) and
// registers its input uses.
static void AppendDef(FlowGraph* flow_graph, Instruction* last, Definition* def) {
  ASSERT(last->next() == nullptr);
  last->LinkTo(def);
  for (intptr_t i = def->InputCount() - 1; i >= 0; --i) {
    Value* input = def->InputAt(i);
    input->definition()->AddInputUse(input);
  }
  flow_graph->AllocateSSAIndex(def);
  def->set_range(Range::Full(kUnboxedInt64));
}

class CheckCombiner : public ValueObject {
 public:
  explicit CheckCombiner(FlowGraph* flow_graph)
      : flow_graph_(flow_graph), zone_(flow_graph->zone()) {}

  bool Run() {
    bool changed = false;
    // Blocks are split as we go; collect first.
    GrowableArray<BlockEntryInstr*> blocks(flow_graph_->reverse_postorder().length());
    for (BlockEntryInstr* b : flow_graph_->reverse_postorder()) blocks.Add(b);
    for (BlockEntryInstr* block : blocks) {
      if (block->InsideTryBlock()) continue;
      if (!(block->IsJoinEntry() || block->IsTargetEntry())) continue;
      if (block->IsJoinEntry() && block->AsJoinEntry()->IsTryEntry()) continue;
      while (block != nullptr) {
        BlockEntryInstr* rest = CombineOne(block);
        if (rest == nullptr) break;
        changed = true;
        block = rest;
      }
    }
    if (changed) {
      flow_graph_->DiscoverBlocks();
      GrowableArray<BitVector*> dominance_frontier;
      flow_graph_->ComputeDominators(&dominance_frontier);
      flow_graph_->ResetLoopHierarchy();
    }
    return changed;
  }

 private:
  // Finds the first group of >= 2 combinable checks in [block] and combines
  // it. Returns the block holding the rest of the code, or null.
  BlockEntryInstr* CombineOne(BlockEntryInstr* block) {
    for (Instruction* first = block->next(); first != nullptr;
         first = first->next()) {
      if (!IsRealBoundsCheck(first)) continue;
      auto head = first->AsGenericCheckBound();
      Definition* length = head->length()->definition();
      Definition* base = nullptr;
      int64_t offset = 0;
      SplitIndex(head->index()->definition(), &base, &offset);
      // Base range: |base| <= 2^40 so base + offset can't wrap.
      Range* br = base->range();
      if (br == nullptr ||
          Range::ConstantMin(br).ConstantValue() < -kMaxSymbol ||
          Range::ConstantMax(br).ConstantValue() > kMaxSymbol) {
        continue;
      }
      if (base->representation() != kUnboxedInt64 &&
          !(base->representation() == kTagged && base->Type()->IsInt() &&
            !base->Type()->is_nullable())) {
        continue;
      }
      GrowableArray<GenericCheckBoundInstr*> group(4);
      GrowableArray<int64_t> offsets(4);
      group.Add(head);
      offsets.Add(offset);
      for (Instruction* cur = first->next(); cur != nullptr; cur = cur->next()) {
        if (IsRealBoundsCheck(cur)) {
          auto check = cur->AsGenericCheckBound();
          Definition* b = nullptr;
          int64_t o = 0;
          SplitIndex(check->index()->definition(), &b, &o);
          if (b == base && check->length()->definition() == length) {
            group.Add(check);
            offsets.Add(o);
            continue;
          }
          break;  // Another check could throw first.
        }
        if (!IsQuiet(cur)) break;
      }
      if (group.length() < 2) continue;
      int64_t min_off = offsets[0], max_off = offsets[0];
      for (int64_t o : offsets) {
        min_off = Utils::Minimum(min_off, o);
        max_off = Utils::Maximum(max_off, o);
      }
      // The base's definition must dominate the first check (it does: every
      // index in the group is computed from it and the head's index is
      // available there).
      if (!head->IsDominatedBy(base)) continue;
      return Combine(block, head, base, length, group, offsets, min_off,
                     max_off);
    }
    return nullptr;
  }

  BlockEntryInstr* Combine(BlockEntryInstr* block,
                           GenericCheckBoundInstr* head,
                           Definition* base,
                           Definition* length,
                           const GrowableArray<GenericCheckBoundInstr*>& group,
                           const GrowableArray<int64_t>& offsets,
                           int64_t min_off,
                           int64_t max_off) {
    if (FLAG_trace_raya_checks) {
      THR_Print("raya-checks: combining %" Pd " checks on v%" Pd
                " + [%" Pd64 ", %" Pd64 "] < v%" Pd " in B%" Pd "\n",
                group.length(), base->ssa_temp_index(), min_off, max_off,
                length->ssa_temp_index(), block->block_id());
    }
    const intptr_t try_index = block->try_index();
    // Split [block] before [head]: the rest moves into [rest].
    JoinEntryInstr* rest = new (zone_) JoinEntryInstr(
        flow_graph_->allocate_block_id(), try_index, DeoptId::kNone);
    Instruction* prev = head->previous();
    block->ReplaceAsPredecessorWith(rest);
    rest->LinkTo(head);
    prev->set_next(nullptr);  // prev is now the last instruction of [block].

    // Guard: (base + min) >= 0 (unless the range proves it) and
    // length - (base + max) - 1 >= 0.
    GuardBuilderAtEnd guard(flow_graph_, block, prev);
    Definition* b64 = guard.AsInt64(base);
    Range* br = base->range();
    const bool low_ok =
        br != nullptr && Range::ConstantMin(br).ConstantValue() + min_off >= 0;
    Definition* acc =
        guard.Op(Token::kSUB, guard.AsInt64(length),
                 guard.Op(Token::kADD, b64, guard.Const(max_off + 1)));
    if (!low_ok) {
      acc = guard.Op(Token::kBIT_OR, acc,
                     guard.Op(Token::kADD, b64, guard.Const(min_off)));
    }
    ConditionInstr* cond = new RelationalOpInstr(
        InstructionSource(), Token::kGTE, new Value(acc),
        new Value(guard.Const(0)), kUnboxedInt64, DeoptId::kNone);

    TargetEntryInstr* fast = new (zone_) TargetEntryInstr(
        flow_graph_->allocate_block_id(), try_index, DeoptId::kNone);
    TargetEntryInstr* slow = new (zone_) TargetEntryInstr(
        flow_graph_->allocate_block_id(), try_index, DeoptId::kNone);
    BranchInstr* branch = new (zone_) BranchInstr(cond, DeoptId::kNone);
    *branch->true_successor_address() = fast;
    *branch->false_successor_address() = slow;
    guard.last()->LinkTo(branch);
    for (intptr_t i = 0; i < branch->InputCount(); i++) {
      Value* input = branch->InputAt(i);
      input->definition()->AddInputUse(input);
    }
    block->set_last_instruction(branch);

    GotoInstr* fast_jump = new (zone_) GotoInstr(rest, DeoptId::kNone);
    fast->LinkTo(fast_jump);
    fast->set_last_instruction(fast_jump);

    // Slow path: the original checks, in order. One of them throws.
    Instruction* cursor = slow;
    for (intptr_t i = 0; i < group.length(); i++) {
      Definition* index = b64;
      if (offsets[i] != 0) {
        auto add = new (zone_) BinaryInt64OpInstr(
            Token::kADD, new Value(b64), new Value(guard.Const(offsets[i])),
            DeoptId::kNone);
        AppendDef(flow_graph_, cursor, add);
        cursor = add;
        index = add;
      }
      auto check = new (zone_) GenericCheckBoundInstr(
          new Value(guard.AsInt64(length)), new Value(index),
          group[i]->deopt_id());
      check->set_inlining_id(group[i]->inlining_id());
      AppendDef(flow_graph_, cursor, check);
      cursor = check;
    }
    GotoInstr* slow_jump = new (zone_) GotoInstr(rest, DeoptId::kNone);
    cursor->LinkTo(slow_jump);
    slow->set_last_instruction(slow_jump);

    // The fast path drops the checks.
    for (GenericCheckBoundInstr* check : group) {
      check->ReplaceUsesWith(check->index()->definition());
      check->RemoveFromGraph();
    }
    return rest;
  }

  // Emits guard arithmetic at the end of a block (after [last]).
  class GuardBuilderAtEnd : public ValueObject {
   public:
    GuardBuilderAtEnd(FlowGraph* fg, BlockEntryInstr* block, Instruction* last)
        : fg_(fg), last_(last) {}
    Definition* Const(int64_t v) {
      return fg_->GetConstant(
          Integer::ZoneHandle(fg_->zone(), Integer::New(v, Heap::kOld)),
          kUnboxedInt64);
    }
    Definition* Append(Definition* d) {
      AppendDef(fg_, last_, d);
      last_ = d;
      return d;
    }
    Definition* Op(Token::Kind k, Definition* l, Definition* r) {
      return Append(new BinaryInt64OpInstr(k, new Value(l), new Value(r),
                                           DeoptId::kNone));
    }
    Definition* AsInt64(Definition* d) {
      if (d->representation() == kUnboxedInt64) return d;
      auto it = converted_.Lookup(d);
      if (it != nullptr) return it->value;
      Definition* r = Append(UnboxInstr::Create(
          kUnboxedInt64, new Value(d), DeoptId::kNone,
          UnboxInstr::ValueMode::kHasValidType));
      converted_.Insert({d, r});
      return r;
    }
    Instruction* last() const { return last_; }

   private:
    FlowGraph* fg_;
    Instruction* last_;
    DirectChainedHashMap<RawPointerKeyValueTrait<Definition, Definition*>>
        converted_;
  };

  FlowGraph* flow_graph_;
  Zone* zone_;
};

// ---------------------------------------------------------------------------
// Interrupt checks of short constant loops.
//
// An innermost loop that makes no calls and runs a constant number of times
// (at most --raya-small-loop-max-trips) does a bounded amount of work, so its
// own CheckStackOverflow only adds latency-free overhead: interrupts are
// still serviced by the enclosing loop's check, or on return, after at most
// that many iterations. It also can't grow the stack.

// Trip count of `for (i = c0; i < limit; i += step)` with constants, or -1.
static intptr_t ConstantTripCount(LoopInfo* loop) {
  JoinEntryInstr* header = loop->header()->AsJoinEntry();
  if (header == nullptr) return -1;
  BranchInstr* branch = header->last_instruction()->AsBranch();
  if (branch == nullptr) return -1;
  auto compare = branch->condition()->AsRelationalOp();
  if (compare == nullptr || compare->kind() != Token::kLT) return -1;
  if (!loop->Contains(branch->true_successor()) ||
      loop->Contains(branch->false_successor())) {
    return -1;
  }
  PhiInstr* phi = compare->left()
                      ->definition()
                      ->OriginalDefinitionIgnoreBoxingAndConstraints()
                      ->AsPhi();
  int64_t limit = 0;
  if (phi == nullptr || phi->block() != header ||
      !IsIntegerConstant(compare->right()
                             ->definition()
                             ->OriginalDefinitionIgnoreBoxingAndConstraints(),
                         &limit)) {
    return -1;
  }
  int64_t initial = 0;
  int64_t step = 0;
  bool have_initial = false, have_step = false;
  for (intptr_t i = 0; i < phi->InputCount(); i++) {
    Definition* in =
        phi->InputAt(i)->definition()->OriginalDefinitionIgnoreBoxingAndConstraints();
    if (!loop->Contains(header->PredecessorAt(i))) {
      int64_t c = 0;
      if (!IsIntegerConstant(in, &c)) return -1;
      if (have_initial && c != initial) return -1;
      initial = c;
      have_initial = true;
    } else {
      auto add = in->AsBinaryIntegerOp();
      int64_t c = 0;
      if (add == nullptr || add->op_kind() != Token::kADD ||
          add->left()->definition()->OriginalDefinitionIgnoreBoxingAndConstraints() != phi ||
          !IsIntegerConstant(add->right()
                                 ->definition()
                                 ->OriginalDefinitionIgnoreBoxingAndConstraints(),
                             &c) ||
          c <= 0 || (have_step && c != step)) {
        return -1;
      }
      step = c;
      have_step = true;
    }
  }
  if (!have_initial || !have_step) return -1;
  if (limit <= initial) return 0;
  // Both are small constants in practice; guard against wrap-around anyway.
  if (limit - initial > (static_cast<int64_t>(1) << 30) || step > (1 << 30)) {
    return -1;
  }
  return static_cast<intptr_t>((limit - initial + step - 1) / step);
}

static bool RemoveShortLoopInterruptChecks(FlowGraph* flow_graph) {
  if (FLAG_raya_small_loop_max_trips <= 0) return false;
  flow_graph->ResetLoopHierarchy();
  const LoopHierarchy& loops = flow_graph->GetLoopHierarchy();
  bool changed = false;
  for (BlockEntryInstr* header : loops.headers()) {
    LoopInfo* loop = header->loop_info();
    if (loop->inner() != nullptr) continue;  // Innermost loops only.
    const intptr_t trips = ConstantTripCount(loop);
    if (trips < 0 || trips > FLAG_raya_small_loop_max_trips) continue;
    CheckStackOverflowInstr* check = nullptr;
    bool call_free = true;
    for (BlockEntryInstr* block : flow_graph->reverse_postorder()) {
      if (!loop->Contains(block)) continue;
      for (Instruction* instr : block->instructions()) {
        if (auto c = instr->AsCheckStackOverflow()) {
          check = c;
        } else if (!IsClonable(instr)) {
          call_free = false;
        }
      }
    }
    if (check == nullptr || !call_free) continue;
    TRACE("raya-checks: removing the interrupt check of loop B%" Pd
          " (%" Pd " iterations)\n",
          header->block_id(), trips);
    check->RemoveFromGraph();
    changed = true;
  }
  if (changed) flow_graph->ResetLoopHierarchy();
  return changed;
}

}  // namespace

bool RayaChecks::Optimize(FlowGraph* flow_graph) {
  if (!CompilerState::Current().is_aot()) return false;
  if (flow_graph->is_huge_method()) return false;
  bool changed = false;
  TRACE("raya-checks: %s\n", flow_graph->function().ToFullyQualifiedCString());
  if (FLAG_raya_loop_versioning) {
    LoopVersioner versioner(flow_graph);
    changed = versioner.Run() || changed;
  }
  if (FLAG_raya_check_combining) {
    CheckCombiner combiner(flow_graph);
    changed = combiner.Run() || changed;
  }
  changed = RemoveShortLoopInterruptChecks(flow_graph) || changed;
  return changed;
}

}  // namespace dart
