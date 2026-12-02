// Raya (SP-008): native SIMD on arm64. See raya_simd.h.

#include "vm/compiler/backend/raya_simd.h"

#include <cmath>
#include <limits>

#if defined(HOST_ARCH_ARM64) && !defined(DART_INCLUDE_SIMULATOR)
#if defined(DART_HOST_OS_MACOS) || defined(DART_HOST_OS_IOS)
#include <sys/sysctl.h>
#elif defined(DART_HOST_OS_LINUX) || defined(DART_HOST_OS_ANDROID)
#include <sys/auxv.h>
#elif defined(DART_HOST_OS_WINDOWS)
#include <processthreadsapi.h>
#endif
#endif

#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/loops.h"
#include "vm/compiler/backend/range_analysis.h"
#include "vm/compiler/backend/raya_vec.h"  // Raya (SP-040)
#include "vm/object.h"
#include "vm/os.h"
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
// Raya (SP-022).
DEFINE_FLAG(bool,
            raya_simd_f32_exact,
            true,
            "Raya: in vectorised loops, compute double ops on Float32List "
            "elements in Float32x4 lanes when that gives the same bits as "
            "the scalar loop (AOT, arm64).");
DEFINE_FLAG(bool,
            raya_simd_reductions,
            true,
            "Raya: vectorise max/min reductions, and + reductions under "
            "@pragma('raya:reassociate') (AOT, arm64).");


// Raya (SP-040): the float64 loop vectoriser also runs on x64, in RayaVec
// registers (raya_vec.h); the rest of this file is arm64 only.
#if defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)

#define TRACE(...)                                                             \
  do {                                                                         \
    if (FLAG_trace_raya_simd) THR_Print(__VA_ARGS__);                            \
  } while (false)

namespace {

#if defined(TARGET_ARCH_ARM64)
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

// Raya (SP-018 hardening): an optional arm64 feature the code may only use
// when this CPU reports it. Asking for it with --raya-simd-dotprod or
// --raya-simd-i8mm on a CPU without it would emit instructions that trap
// (SIGILL), so the flag is ignored there, with one warning per process, and
// the intrinsics' Raya bodies run. The probe is the host's: JIT code runs
// here, and gen_snapshot on an arm64 host compiles for a CPU like its own.
// A cross compiler (another host architecture, or the simulator) can't see
// the target CPU and keeps the flag as given.
enum class ArmFeature { kDotProd, kI8mm };

bool HostReports(ArmFeature feature) {
#if defined(HOST_ARCH_ARM64) && !defined(DART_INCLUDE_SIMULATOR)
#if defined(DART_HOST_OS_MACOS) || defined(DART_HOST_OS_IOS)
  const char* name = feature == ArmFeature::kDotProd
                         ? "hw.optional.arm.FEAT_DotProd"
                         : "hw.optional.arm.FEAT_I8MM";
  int value = 0;
  size_t size = sizeof(value);
  return sysctlbyname(name, &value, &size, nullptr, 0) == 0 && value != 0;
#elif defined(DART_HOST_OS_LINUX) || defined(DART_HOST_OS_ANDROID)
  // HWCAP_ASIMDDP (AT_HWCAP bit 20) and HWCAP2_I8MM (AT_HWCAP2 bit 13), from
  // the kernel's arch/arm64/include/uapi/asm/hwcap.h.
  return feature == ArmFeature::kDotProd
             ? (getauxval(AT_HWCAP) & (1UL << 20)) != 0
             : (getauxval(AT_HWCAP2) & (1UL << 13)) != 0;
#elif defined(DART_HOST_OS_WINDOWS)
  // PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE (43); Windows has no I8MM probe.
  return feature == ArmFeature::kDotProd && IsProcessorFeaturePresent(43);
#else
  return false;  // No probe for this OS: the Raya bodies are always correct.
#endif
#else
  return true;
#endif
}

bool UsableFeature(ArmFeature feature) {
  const bool reported = HostReports(feature);
  if (!reported) {
    const bool dotprod = feature == ArmFeature::kDotProd;
    OS::PrintErr(
        "Raya: --raya-simd-%s is ignored: this CPU does not report %s, so "
        "the %s intrinsics run their Raya bodies.\n",
        dotprod ? "dotprod" : "i8mm", dotprod ? "FEAT_DotProd" : "FEAT_I8MM",
        dotprod ? "int8 dot-product" : "int8 matrix multiply-accumulate");
  }
  return reported;
}

// Raya (SP-018): ops that need an optional arm64 feature.
bool FeatureEnabled(const Intrinsic& in) {
  switch (in.kind) {
    case SimdOpInstr::kRayaInt32x4Sdot:
    case SimdOpInstr::kRayaInt32x4Udot: {
      if (!FLAG_raya_simd_dotprod) return false;
      static const bool usable = UsableFeature(ArmFeature::kDotProd);
      return usable;
    }
    case SimdOpInstr::kRayaInt32x4Smmla:
    case SimdOpInstr::kRayaInt32x4Ummla:
    case SimdOpInstr::kRayaInt32x4Usmmla: {
      if (!FLAG_raya_simd_i8mm) return false;
      static const bool usable = UsableFeature(ArmFeature::kI8mm);
      return usable;
    }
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

#endif  // defined(TARGET_ARCH_ARM64)

// ---------------------------------------------------------------------------
// 3. Loop vectorisation.

// Four elements per vector iteration. Every double of the scalar body becomes
// two Float64x2 values (elements 0-1 and 2-3); a float becomes one Float32x4;
// a comparison becomes two 64-bit-lane masks.
// Raya (SP-022): a double computed in float lanes (see MarkFloatOps) is one
// Float32x4 instead, and a comparison in a raya:simd-f32 body one 32-bit-lane
// mask. For a double, f32 is its value rounded to float. A double may hold
// both forms; the missing one is made at its first use (widened with FCVTL/
// FCVTL2, or narrowed with FCVTN). The vector body is one block, so that use
// comes after the definition and before every later use.
struct VecValue : public ZoneObject {
  Definition* lo = nullptr;
  Definition* hi = nullptr;
  Definition* f32 = nullptr;
};

// Raya (SP-022): a reduction s = phi(s0, s op x) of the loop header, op one of
// +, max, min on doubles.
struct Reduction : public ZoneObject {
  enum Op { kAdd, kMax, kMin };
  Op op = kAdd;
  PhiInstr* phi = nullptr;        // s
  Definition* init = nullptr;     // s0
  Definition* step = nullptr;     // s op x
  Definition* operand = nullptr;  // x
  bool seen = false;
  // Transform state: two Float64x2 accumulators (lanes of elements 0-1 and
  // 2-3), their values after the vector body, and the combined result.
  Definition* identity = nullptr;
  PhiInstr* acc_lo = nullptr;
  PhiInstr* acc_hi = nullptr;
  Definition* next_lo = nullptr;
  Definition* next_hi = nullptr;
  Definition* result = nullptr;

  SimdOpInstr::Kind VectorKind() const {
    switch (op) {
      case kAdd:
        return SimdOpInstr::kFloat64x2Add;
      case kMax:
        return SimdOpInstr::kFloat64x2Max;
      case kMin:
        return SimdOpInstr::kFloat64x2Min;
    }
    UNREACHABLE();
    return SimdOpInstr::kIllegalSimdOp;
  }
};

// Raya (SP-022): the function a loop's code comes from, the callee for a loop
// the inliner brought into this graph, else the graph's own function. Blocks
// carry no inlining id, so it is read from the header's instructions (its
// interrupt check and its loop test).
const Function& LoopFunction(FlowGraph* flow_graph, BlockEntryInstr* header) {
  const GrowableArray<const Function*>& functions =
      flow_graph->inlining_info().inline_id_to_function;
  for (ForwardInstructionIterator it(header); !it.Done(); it.Advance()) {
    Instruction* instr = it.Current();
    if (!instr->has_inlining_id()) continue;
    const intptr_t id = instr->inlining_id();
    if (id < functions.length()) return *functions[id];
  }
  return flow_graph->function();
}

// Raya (SP-022): @pragma('<name>') on the function, read like the
// raya:simd intrinsics' pragma.
bool HasPragma(const Function& function, const char* name) {
  if (!function.has_pragma()) return false;
  Thread* thread = Thread::Current();
  const String& pragma =
      String::Handle(thread->zone(), Symbols::New(thread, name));
  return Library::FindPragma(thread, /*only_core=*/false, function, pragma);
}

SimdOpInstr::Kind Float64x2Compare(Token::Kind kind) {
  switch (kind) {
    case Token::kLT:
      return SimdOpInstr::kRayaFloat64x2LessThan;
    case Token::kLTE:
      return SimdOpInstr::kRayaFloat64x2LessThanOrEqual;
    case Token::kGT:
      return SimdOpInstr::kRayaFloat64x2GreaterThan;
    case Token::kGTE:
      return SimdOpInstr::kRayaFloat64x2GreaterThanOrEqual;
    case Token::kEQ:
      return SimdOpInstr::kRayaFloat64x2Equal;
    case Token::kNE:
      return SimdOpInstr::kRayaFloat64x2NotEqual;
    default:
      UNREACHABLE();
      return SimdOpInstr::kIllegalSimdOp;
  }
}

// Raya (SP-022): the same comparisons on float lanes (32-bit-lane masks).
SimdOpInstr::Kind Float32x4Compare(Token::Kind kind) {
  switch (kind) {
    case Token::kLT:
      return SimdOpInstr::kFloat32x4LessThan;
    case Token::kLTE:
      return SimdOpInstr::kFloat32x4LessThanOrEqual;
    case Token::kGT:
      return SimdOpInstr::kFloat32x4GreaterThan;
    case Token::kGTE:
      return SimdOpInstr::kFloat32x4GreaterThanOrEqual;
    case Token::kEQ:
      return SimdOpInstr::kFloat32x4Equal;
    case Token::kNE:
      return SimdOpInstr::kFloat32x4NotEqual;
    default:
      UNREACHABLE();
      return SimdOpInstr::kIllegalSimdOp;
  }
}

class LoopVectorizer : public RayaLoopTransform {
 public:
  LoopVectorizer(FlowGraph* flow_graph, LoopInfo* loop)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        loop_(loop),
        header_(loop->header()->AsJoinEntry()),
        accepted_(new (zone_)
                      BitVector(zone_, flow_graph->current_ssa_temp_index())),
        f32_ops_(new (zone_)
                     BitVector(zone_, flow_graph->current_ssa_temp_index())),
        arrays_(4),
        order_(4),
        reductions_(1),
        values_(zone_, flow_graph->current_ssa_temp_index()),
        splats_(4),
        splats32_(4) {
    values_.FillWith(nullptr, 0, flow_graph->current_ssa_temp_index());
#if defined(TARGET_ARCH_X64)
    width_ = RayaVec::MaxWidth();
    lanes_ = width_ / 8;
#endif
  }

  bool Analyze();
  void Transform() override;
  // DiscoverBlocks may reorder a join's predecessors; put each phi input back
  // on its edge.
  void FixPhiInputs() override;
  bool IsHeader(JoinEntryInstr* join) const override {
    return join == header_;
  }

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
  bool IsDoubleDef(Definition* def) const {
    if (def->representation() != kUnboxedDouble) return false;
    return Accepted(def) || IsInvariant(def);
  }
  bool IsDoubleOperand(Value* value) const {
    return IsDoubleDef(value->definition());
  }
  bool IsTypedDataAccess(Definition* array,
                         Value* index,
                         bool index_unboxed,
                         intptr_t index_scale,
                         intptr_t cid);
  bool CheckInstruction(Instruction* instr, bool in_arm);
  bool CheckBlock(BlockEntryInstr* block, bool in_arm);
  // Raya (SP-022).
  bool AnalyzeReduction(PhiInstr* phi);
  Reduction* FindReduction(Instruction* instr) const {
    for (Reduction* r : reductions_) {
      if (r->step == instr) return r;
    }
    return nullptr;
  }
  bool IsFloatExact(Value* value) const;
  bool IsFloatExactOp(Definition* def) const;
  void MarkFloatOps();
  // A double op computed in Float32x4 lanes.
  bool IsF32(Definition* def) const {
    return def->HasSSATemp() && def->ssa_temp_index() < f32_ops_->length() &&
           f32_ops_->Contains(def->ssa_temp_index());
  }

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
    return Emit(MakeOp(kind, in));
  }
  // A Float64x2 SimdOp on arm64; Raya (SP-040): on x64 the RayaVecOp of
  // register width width_ that computes the same lanes.
  Definition* MakeOp(SimdOpInstr::Kind kind,
                     std::initializer_list<Definition*> in);
  VecValue* Pair(Definition* def);
  Definition* F32(Definition* def);  // Raya (SP-022)
  VecValue* Value4(Definition* def) {
    return values_[def->ssa_temp_index()];
  }
  void SetValue(Definition* def, VecValue* value) {
    values_[def->ssa_temp_index()] = value;
  }
  Definition* SecondIndex();
  void EmitInstruction(Instruction* instr);
  void EmitSelects(JoinEntryInstr* join);
  // Raya (SP-022).
  PhiInstr* Accumulator(JoinEntryInstr* vheader, Definition* init);
  void EmitReductionStep(Reduction* r);
  void EmitReductionResult(Reduction* r);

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
  // Raya (SP-022): start isn't proven >= 0; the vector loop's limit is
  // clamped to start for a negative start.
  bool guard_start_ = false;
  Definition* increment_ = nullptr;
  CheckStackOverflowInstr* check_ = nullptr;
  intptr_t stores_ = 0;
  BitVector* accepted_;
  // Raya (SP-022): double ops computed in Float32x4 lanes.
  BitVector* f32_ops_;
  intptr_t f32_count_ = 0;
  // Raya (SP-022): @pragma('raya:reassociate') on the loop's function.
  bool reassociate_ = false;
  // Raya (SP-022): the whole body in float lanes (@pragma('raya:simd-f32'),
  // Float32List accesses only).
  bool f32_body_ = false;
  bool has_f64_access_ = false;
  GrowableArray<Definition*> arrays_;
  // Body blocks in emission order; a diamond is (branch block), T, F, join.
  GrowableArray<BlockEntryInstr*> order_;
  GrowableArray<Reduction*> reductions_;  // Raya (SP-022)
  // Raya (SP-040): doubles per register (lo, hi): 2 on arm64 (Float64x2), on
  // x64 RayaVec::MaxWidth() / 8; a vector iteration does 2 * lanes_.
  intptr_t lanes_ = 2;
  intptr_t width_ = 16;

  // Transform state.
  Instruction* cursor_ = nullptr;
  PhiInstr* vi_ = nullptr;
  Definition* vi2_ = nullptr;
  ZoneGrowableArray<VecValue*> values_;
  GrowableArray<std::pair<Definition*, Definition*>> splats_;
  // Raya (SP-022): Float32x4 splats of invariant doubles.
  GrowableArray<std::pair<Definition*, Definition*>> splats32_;
  BlockEntryInstr* vexit_ = nullptr;
  BlockEntryInstr* vbody_end_ = nullptr;
  BlockEntryInstr* backedge_ = nullptr;
  Definition* vi_next_ = nullptr;
  // Masks of the branch that ends the current block (lo, hi).
  Definition* mask_lo_ = nullptr;
  Definition* mask_hi_ = nullptr;
  // Raya (SP-022): its mask in a raya:simd-f32 body.
  Definition* mask_f32_ = nullptr;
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
#if defined(TARGET_ARCH_X64)
  // Raya (SP-040): x64 vectorises Float64List loops only.
  if (cid == kTypedDataFloat32ArrayCid) {
    return Reject("Float32List access (x64: Float64List loops only)");
  }
#endif
  if (array->representation() != kTagged || !IsInvariant(array)) {
    return Reject("array is not a loop-invariant typed-data object");
  }
  const intptr_t size = cid == kTypedDataFloat32ArrayCid ? 4 : 8;
  if (!index_unboxed || index_scale != size || !IsIndex(index)) {
    return Reject("access not at the induction variable");
  }
  if (cid == kTypedDataFloat64ArrayCid) has_f64_access_ = true;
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
  if (Reduction* r = FindReduction(instr)) {
    // Raya (SP-022): s op x, once per iteration, x computed by the body or
    // invariant.
    if (in_arm) return Reject("reduction step inside an if");
    if (!IsDoubleDef(r->operand)) {
      return Reject("reduction operand not computed by the loop body");
    }
    r->seen = true;
    return true;
  }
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

  // One int64 phi: the induction variable, i + 1 per iteration. Raya
  // (SP-022): every other phi must be a reduction (checked below).
  if (header_->phis() == nullptr) return Reject("no induction variable");
  GrowableArray<PhiInstr*> carried;
  for (PhiInstr* phi : *header_->phis()) {
    if (!phi->is_alive()) continue;
    if (phi->representation() == kUnboxedInt64) {
      if (iv_ != nullptr) return Reject("loop-carried value other than i");
      iv_ = phi;
    } else {
      carried.Add(phi);
    }
  }
  if (iv_ == nullptr) {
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
  // start >= 0: the vector loop has no bounds checks below index 0. Raya
  // (SP-022): when that isn't proven (a start passed in), Transform makes the
  // vector loop run no iteration for a negative start, so the scalar loop
  // meets index start (and throws) exactly as before.
  bool non_negative = RangeUtils::IsPositive(start_->range());
  if (start_->IsConstant() && start_->AsConstant()->value().IsInteger()) {
    non_negative = Integer::Cast(start_->AsConstant()->value()).Value() >= 0;
  }
  guard_start_ = !non_negative;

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

  // Raya (SP-022): the pragmas of the function the loop comes from, then the
  // reductions.
  const Function& function = LoopFunction(flow_graph_, header_);
  reassociate_ = HasPragma(function, "raya:reassociate");
  const bool f32_pragma = HasPragma(function, "raya:simd-f32");
  for (PhiInstr* phi : carried) {
    if (!AnalyzeReduction(phi)) return false;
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
  for (Reduction* r : reductions_) {
    if (!r->seen) return Reject("reduction step outside the loop body");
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
  if (stores_ == 0 && reductions_.is_empty()) {
    return Reject("no stores and no reductions");
  }
  // Raya (SP-022). Loops mixing Float64List and Float32List ignore the
  // raya:simd-f32 pragma.
  f32_body_ = f32_pragma && !has_f64_access_ && !arrays_.is_empty();
  MarkFloatOps();
  TRACE("RayaSimd: vectorising loop B%" Pd " (%" Pd " blocks, %" Pd
        " arrays, %" Pd " stores, %" Pd " reductions, %" Pd
        " float-lane ops%s)\n",
        header_->block_id(), order_.length(), arrays_.length(), stores_,
        reductions_.length(), f32_count_,
        f32_body_ ? ", raya:simd-f32 body" : "");
  return true;
}

// Raya (SP-022): s = phi(s0, s op x) with op + (only under
// @pragma('raya:reassociate')), max or min on doubles; s is used in the loop
// only by its step (it may be used after the loop), and the step only by the
// phi.
bool LoopVectorizer::AnalyzeReduction(PhiInstr* phi) {
  if (!FLAG_raya_simd_reductions) {
    return Reject("loop-carried value other than i");
  }
  if (phi->representation() != kUnboxedDouble) {
    return Reject("loop-carried value is not an unboxed double");
  }
  auto* r = new (zone_) Reduction();
  r->phi = phi;
  r->init = phi->InputAt(pre_)->definition();
  r->step = phi->InputAt(1 - pre_)->definition();
  if (r->init->representation() != kUnboxedDouble ||
      !InLoop(r->step->GetBlock()) || r->step->GetBlock() == header_) {
    return Reject("reduction shape");
  }
  Value* left = nullptr;
  Value* right = nullptr;
  if (auto* op = r->step->AsBinaryDoubleOp()) {
    // s - x is not a reduction: it isn't associative.
    if (op->op_kind() != Token::kADD ||
        op->representation() != kUnboxedDouble) {
      return Reject("loop-carried double that isn't s + x, max or min");
    }
    if (!reassociate_) {
      return Reject("s + x without @pragma('raya:reassociate')");
    }
    r->op = Reduction::kAdd;
    left = op->left();
    right = op->right();
  } else if (auto* mm = r->step->AsMathMinMax()) {
    if (mm->representation() != kUnboxedDouble) {
      return Reject("min/max reduction is not on doubles");
    }
    r->op = mm->op_kind() == MethodRecognizer::kMathMax ? Reduction::kMax
                                                        : Reduction::kMin;
    left = mm->left();
    right = mm->right();
  } else {
    return Reject("loop-carried double that isn't s + x, max or min");
  }
  if (left->definition() == phi && right->definition() != phi) {
    r->operand = right->definition();
  } else if (right->definition() == phi && left->definition() != phi) {
    r->operand = left->definition();
  } else {
    return Reject("reduction step doesn't use s exactly once");
  }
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

// Raya (SP-022): an operand whose double value is a float: the widening of a
// float the body computes, or an invariant constant exactly representable as
// a float (NaN excluded).
bool LoopVectorizer::IsFloatExact(Value* value) const {
  Definition* def = value->definition();
  if (auto* conv = def->AsFloatToDouble()) return Accepted(conv);
  if (!IsInvariant(def) || !value->BindsToConstant() ||
      !value->BoundConstant().IsDouble()) {
    return false;
  }
  const double d = Double::Cast(value->BoundConstant()).value();
  if (std::isnan(d)) return false;
  if (!std::isinf(d) && std::fabs(d) > std::numeric_limits<float>::max()) {
    return false;  // (float)d would be undefined behaviour.
  }
  return static_cast<double>(static_cast<float>(d)) == d;
}

// Raya (SP-022): every operand float-exact and every use a DoubleToFloat.
bool LoopVectorizer::IsFloatExactOp(Definition* def) const {
  for (intptr_t i = 0; i < def->InputCount(); i++) {
    if (!IsFloatExact(def->InputAt(i))) return false;
  }
  for (Value* use = def->input_use_list(); use != nullptr;
       use = use->next_use()) {
    if (!use->instruction()->IsDoubleToFloat() ||
        !InLoop(use->instruction()->GetBlock())) {
      return false;
    }
  }
  return def->env_use_list() == nullptr;
}

// Raya (SP-022): the double ops computed in Float32x4 lanes: all of them in a
// raya:simd-f32 body, else (--raya-simd-f32-exact) those where float lanes
// give the scalar loop's bits (see raya_simd.h). Reduction steps are not
// accepted values, so they always accumulate in Float64x2.
void LoopVectorizer::MarkFloatOps() {
#if defined(TARGET_ARCH_X64)
  return;  // Raya (SP-040): no float lanes on x64.
#endif
  if (!f32_body_ && !FLAG_raya_simd_f32_exact) return;
  for (BlockEntryInstr* block : order_) {
    for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
      Definition* def = it.Current()->AsDefinition();
      if (def == nullptr || !Accepted(def)) continue;
      if (!def->IsBinaryDoubleOp() && !def->IsUnaryDoubleOp()) continue;
      if (f32_body_ || IsFloatExactOp(def)) {
        f32_ops_->Add(def->ssa_temp_index());
        f32_count_++;
      }
    }
  }
}

Definition* LoopVectorizer::MakeOp(SimdOpInstr::Kind kind,
                                   std::initializer_list<Definition*> in) {
#if defined(TARGET_ARCH_X64)
  // Raya (SP-040): the same lanes in a RayaVec register; nothing fuses or
  // reassociates (each scalar op is one vector op).
  RayaVecOpInstr::Op op;
  bool swap = false, swap3 = false;
  switch (kind) {
    case SimdOpInstr::kFloat64x2Add:
      op = RayaVecOpInstr::kFAdd;
      break;
    case SimdOpInstr::kFloat64x2Sub:
      op = RayaVecOpInstr::kFSub;
      break;
    case SimdOpInstr::kFloat64x2Mul:
      op = RayaVecOpInstr::kFMul;
      break;
    case SimdOpInstr::kFloat64x2Div:
      op = RayaVecOpInstr::kFDiv;
      break;
    case SimdOpInstr::kFloat64x2Negate:
      op = RayaVecOpInstr::kFNeg;
      break;
    case SimdOpInstr::kFloat64x2Sqrt:
      op = RayaVecOpInstr::kFSqrt;
      break;
    case SimdOpInstr::kFloat64x2Max:
      op = RayaVecOpInstr::kFMax;
      break;
    case SimdOpInstr::kFloat64x2Min:
      op = RayaVecOpInstr::kFMin;
      break;
    case SimdOpInstr::kFloat64x2Splat:
      op = RayaVecOpInstr::kFSplat;
      break;
    case SimdOpInstr::kRayaFloat64x2Select:
      // (mask, t, f) -> RayaVecOp's (f, t, mask).
      op = RayaVecOpInstr::kSelect;
      swap3 = true;
      break;
    case SimdOpInstr::kRayaFloat64x2Sum:
      op = RayaVecOpInstr::kFSum;
      break;
    case SimdOpInstr::kRayaFloat64x2Equal:
      op = RayaVecOpInstr::kFCmpEq;
      break;
    case SimdOpInstr::kRayaFloat64x2NotEqual:
      op = RayaVecOpInstr::kFCmpNe;
      break;
    case SimdOpInstr::kRayaFloat64x2LessThan:
      op = RayaVecOpInstr::kFCmpLt;
      break;
    case SimdOpInstr::kRayaFloat64x2LessThanOrEqual:
      op = RayaVecOpInstr::kFCmpLe;
      break;
    case SimdOpInstr::kRayaFloat64x2GreaterThan:
      op = RayaVecOpInstr::kFCmpLt;
      swap = true;
      break;
    case SimdOpInstr::kRayaFloat64x2GreaterThanOrEqual:
      op = RayaVecOpInstr::kFCmpLe;
      swap = true;
      break;
    default:
      UNREACHABLE();
  }
  InputsArray inputs(zone_, in.size());
  for (Definition* d : in) inputs.Add(new (zone_) Value(d));
  if (swap) {
    Value* t = inputs[0];
    inputs[0] = inputs[1];
    inputs[1] = t;
  }
  if (swap3) {
    Value* t = inputs[0];
    inputs[0] = inputs[2];
    inputs[2] = t;
  }
  return new (zone_) RayaVecOpInstr(std::move(inputs), op, width_, 0);
#else
  return SimdOpInstr::CreateRaya(zone_, kind, in);
#endif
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
    Definition* splat =
        InPreheader(MakeOp(SimdOpInstr::kFloat64x2Splat, {def}));
    splats_.Add({def, splat});
    auto* v = new (zone_) VecValue();
    v->lo = v->hi = splat;
    return v;
  }
  VecValue* v = Value4(def);
  ASSERT(v != nullptr);
  if (v->lo == nullptr) {
    // Raya (SP-022): a double held in float lanes, widened at its first use
    // as a pair (exact: every float is a double).
    ASSERT(v->f32 != nullptr);
    v->lo = Op(SimdOpInstr::kFloat32x4ToFloat64x2, {v->f32});
    v->hi = Op(SimdOpInstr::kRayaFloat32x4HighToFloat64x2, {v->f32});
  }
  return v;
}

// Raya (SP-022): a double's value in float lanes (rounded to float). An
// invariant is narrowed and splatted once in the preheader (Float32x4Splat is
// FCVT, which is DoubleToFloat, then DUP).
Definition* LoopVectorizer::F32(Definition* def) {
  if (IsInvariant(def)) {
    ASSERT(def->representation() == kUnboxedDouble);
    for (auto& s : splats32_) {
      if (s.first == def) return s.second;
    }
    Definition* splat = InPreheader(
        SimdOpInstr::CreateRaya(zone_, SimdOpInstr::kFloat32x4Splat, {def}));
    splats32_.Add({def, splat});
    return splat;
  }
  VecValue* v = Value4(def);
  ASSERT(v != nullptr);
  if (v->f32 == nullptr) {
    ASSERT(v->lo != nullptr);
    v->f32 = Op(SimdOpInstr::kRayaFloat64x2PairToFloat32x4, {v->lo, v->hi});
  }
  return v->f32;
}

// Raya (SP-022): a reduction's accumulator, a Float64x2 phi of the vector
// header starting at [init].
PhiInstr* LoopVectorizer::Accumulator(JoinEntryInstr* vheader,
                                      Definition* init) {
  auto* phi = new (zone_) PhiInstr(vheader, 2);
  flow_graph_->AllocateSSAIndex(phi);
  phi->mark_alive();
  phi->set_representation(RayaVecOpInstr::VecRep(width_));  // Raya (SP-040)
  phi->SetInputAt(0, new (zone_) Value(init));
  init->AddInputUse(phi->InputAt(0));
  vheader->InsertPhi(phi);
  return phi;
}

// Raya (SP-022): acc = acc op x, lane-wise, in both accumulators. x is a
// double pair (a float-lane value is widened first: a reduction accumulates
// in double even in a raya:simd-f32 body).
void LoopVectorizer::EmitReductionStep(Reduction* r) {
  VecValue* x = Pair(r->operand);
  r->next_lo = Op(r->VectorKind(), {r->acc_lo, x->lo});
  r->next_hi = Op(r->VectorKind(), {r->acc_hi, x->hi});
}

// Raya (SP-022): in the vector exit, acc_lo op acc_hi lane-wise, then lane 0
// op lane 1, then op s0 last (for +, an empty vector loop gives
// -0.0 + s0 == s0); the result enters the scalar loop, which finishes the
// tail. For max and min the order doesn't change the value.
void LoopVectorizer::EmitReductionResult(Reduction* r) {
  Definition* both = Op(r->VectorKind(), {r->acc_lo, r->acc_hi});
  Definition* result = nullptr;
  if (r->op == Reduction::kAdd) {
    Definition* h = Op(SimdOpInstr::kRayaFloat64x2Sum, {both});
    result = Emit(new (zone_) BinaryDoubleOpInstr(
        Token::kADD, new (zone_) Value(h), new (zone_) Value(r->init),
        DeoptId::kNone, header_->source()));
  } else {
    const MethodRecognizer::Kind kind = r->op == Reduction::kMax
                                            ? MethodRecognizer::kMathMax
                                            : MethodRecognizer::kMathMin;
#if defined(TARGET_ARCH_X64)
    // Raya (SP-040): the lanes of one register, as math.max / math.min.
    InputsArray inputs(zone_, 1);
    inputs.Add(new (zone_) Value(both));
    Definition* h = Emit(new (zone_) RayaVecOpInstr(
        std::move(inputs),
        r->op == Reduction::kMax ? RayaVecOpInstr::kFMaxLane
                                 : RayaVecOpInstr::kFMinLane,
        width_, 0));
#else
    Definition* x = Op(SimdOpInstr::kFloat64x2GetX, {both});
    Definition* y = Op(SimdOpInstr::kFloat64x2GetY, {both});
    Definition* h = Emit(new (zone_) MathMinMaxInstr(
        kind, new (zone_) Value(x), new (zone_) Value(y), DeoptId::kNone,
        kUnboxedDouble));
#endif
    result = Emit(new (zone_) MathMinMaxInstr(
        kind, new (zone_) Value(h), new (zone_) Value(r->init), DeoptId::kNone,
        kUnboxedDouble));
  }
  r->result = result;
  Value* input = r->phi->InputAt(pre_);
  input->RemoveFromUseList();
  Value* from_vector = new (zone_) Value(result);
  r->phi->SetInputAt(pre_, from_vector);
  result->AddInputUse(from_vector);
}

Definition* LoopVectorizer::SecondIndex() {
  if (vi2_ == nullptr) {
    vi2_ = Emit(new (zone_) BinaryInt64OpInstr(Token::kADD, new (zone_) Value(vi_),
                                               new (zone_) Value(Int(lanes_)),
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
#if defined(TARGET_ARCH_X64)
      // Raya (SP-040).
      v->lo = Emit(new (zone_) RayaVecLoadInstr(
          new (zone_) Value(array), new (zone_) Value(vi_), 0, width_));
      v->hi = Emit(new (zone_) RayaVecLoadInstr(
          new (zone_) Value(array), new (zone_) Value(vi_), lanes_, width_));
#else
      v->lo = Emit(new (zone_) LoadIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(vi_), true, 8,
          kTypedDataFloat64x2ArrayCid, kAlignedAccess, DeoptId::kNone,
          load->source()));
      v->hi = Emit(new (zone_) LoadIndexedInstr(
          new (zone_) Value(array), new (zone_) Value(SecondIndex()), true, 8,
          kTypedDataFloat64x2ArrayCid, kAlignedAccess, DeoptId::kNone,
          load->source()));
#endif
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
#if defined(TARGET_ARCH_X64)
      // Raya (SP-040).
      EmitEffect(new (zone_) RayaVecStoreInstr(
          new (zone_) Value(array), new (zone_) Value(vi_),
          new (zone_) Value(p->lo), 0, width_));
      EmitEffect(new (zone_) RayaVecStoreInstr(
          new (zone_) Value(array), new (zone_) Value(vi_),
          new (zone_) Value(p->hi), lanes_, width_));
#else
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
#endif
    }
  } else if (Reduction* r = FindReduction(instr)) {
    EmitReductionStep(r);  // Raya (SP-022)
  } else if (auto* op = instr->AsBinaryDoubleOp()) {
    // Raya (SP-022): one Float32x4 op for a float-lane op.
    const bool f32 = IsF32(op);
    SimdOpInstr::Kind kind = SimdOpInstr::kIllegalSimdOp;
    switch (op->op_kind()) {
      case Token::kADD:
        kind = f32 ? SimdOpInstr::kFloat32x4Add : SimdOpInstr::kFloat64x2Add;
        break;
      case Token::kSUB:
        kind = f32 ? SimdOpInstr::kFloat32x4Sub : SimdOpInstr::kFloat64x2Sub;
        break;
      case Token::kMUL:
        kind = f32 ? SimdOpInstr::kFloat32x4Mul : SimdOpInstr::kFloat64x2Mul;
        break;
      case Token::kDIV:
        kind = f32 ? SimdOpInstr::kFloat32x4Div : SimdOpInstr::kFloat64x2Div;
        break;
      default:
        UNREACHABLE();
    }
    if (f32) {
      Definition* a = F32(op->left()->definition());
      Definition* b = F32(op->right()->definition());
      v->f32 = Op(kind, {a, b});
    } else {
      VecValue* a = Pair(op->left()->definition());
      VecValue* b = Pair(op->right()->definition());
      v->lo = Op(kind, {a->lo, b->lo});
      v->hi = Op(kind, {a->hi, b->hi});
    }
    SetValue(op, v);
  } else if (instr->IsUnaryDoubleOp() && IsF32(instr->AsUnaryDoubleOp())) {
    // Raya (SP-022).
    auto* op = instr->AsUnaryDoubleOp();
    Definition* a = F32(op->value()->definition());
    switch (op->op_kind()) {
      case Token::kNEGATE:
        v->f32 = Op(SimdOpInstr::kFloat32x4Negate, {a});
        break;
      case Token::kSQRT:
        v->f32 = Op(SimdOpInstr::kFloat32x4Sqrt, {a});
        break;
      case Token::kSQUARE:
        v->f32 = Op(SimdOpInstr::kFloat32x4Mul, {a, a});
        break;
      default:
        UNREACHABLE();
    }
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
    // Raya (SP-022): the float lanes are the double's value; Pair widens them
    // only if some use needs the double pair.
    v->f32 = Value4(conv->value()->definition())->f32;
    SetValue(conv, v);
  } else if (auto* conv = instr->AsDoubleToFloat()) {
    Definition* value = conv->value()->definition();
    if (f32_body_ || IsF32(value)) {
      // Raya (SP-022): already in float lanes.
      v->f32 = F32(value);
    } else {
      VecValue* a = Pair(value);
      v->f32 = Op(SimdOpInstr::kRayaFloat64x2PairToFloat32x4, {a->lo, a->hi});
    }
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
    Definition* if_true = phi->InputAt(t)->definition();
    Definition* if_false = phi->InputAt(1 - t)->definition();
    auto* v = new (zone_) VecValue();
    if (f32_body_) {
      // Raya (SP-022): one BSL on float lanes.
      v->f32 = Op(SimdOpInstr::kInt32x4Select,
                  {mask_f32_, F32(if_true), F32(if_false)});
    } else {
      VecValue* a = Pair(if_true);
      VecValue* b = Pair(if_false);
      v->lo = Op(SimdOpInstr::kRayaFloat64x2Select, {mask_lo_, a->lo, b->lo});
      v->hi = Op(SimdOpInstr::kRayaFloat64x2Select, {mask_hi_, a->hi, b->hi});
    }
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
  // Raya (SP-040): 2 * lanes_ elements per vector iteration (4 on arm64).
  CompilerState::Current().raya_note_fpu_width(width_);
  Definition* limit = InPreheader(new (zone_) BinaryInt64OpInstr(
      Token::kSUB, new (zone_) Value(m), new (zone_) Value(Int(2 * lanes_ - 1)),
      DeoptId::kNone));
  if (guard_start_) {
    // Raya (SP-022): limit = start < 0 ? start : limit, branch-free:
    // g = start >> 63 (all ones when negative), limit += (start - limit) & g.
    // Wrapping arithmetic gives exactly start when g is all ones.
    Definition* g = InPreheader(new (zone_) BinaryInt64OpInstr(
        Token::kSHR, new (zone_) Value(start_), new (zone_) Value(Int(63)),
        DeoptId::kNone));
    Definition* d = InPreheader(new (zone_) BinaryInt64OpInstr(
        Token::kSUB, new (zone_) Value(start_), new (zone_) Value(limit),
        DeoptId::kNone));
    Definition* t = InPreheader(new (zone_) BinaryInt64OpInstr(
        Token::kBIT_AND, new (zone_) Value(d), new (zone_) Value(g),
        DeoptId::kNone));
    limit = InPreheader(new (zone_) BinaryInt64OpInstr(
        Token::kADD, new (zone_) Value(limit), new (zone_) Value(t),
        DeoptId::kNone));
  }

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

  // Raya (SP-022): two accumulators per reduction, every lane starting at the
  // identity of its op: -0.0 for + (-0.0 + x == x for every x, so a sum of
  // -0.0 stays -0.0), -infinity for max, +infinity for min.
  for (Reduction* r : reductions_) {
    double identity = -0.0;
    if (r->op == Reduction::kMax) {
      identity = -std::numeric_limits<double>::infinity();
    } else if (r->op == Reduction::kMin) {
      identity = std::numeric_limits<double>::infinity();
    }
    Definition* id = flow_graph_->GetConstant(
        Double::ZoneHandle(zone_, Double::NewCanonical(identity)),
        kUnboxedDouble);
    r->identity = InPreheader(MakeOp(SimdOpInstr::kFloat64x2Splat, {id}));
    r->acc_lo = Accumulator(vheader, r->identity);
    r->acc_hi = Accumulator(vheader, r->identity);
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
      Definition* left = cmp->left()->definition();
      Definition* right = cmp->right()->definition();
      if (f32_body_) {
        // Raya (SP-022): compared in float lanes.
        mask_f32_ =
            Op(Float32x4Compare(cmp->kind()), {F32(left), F32(right)});
      } else {
        const SimdOpInstr::Kind kind = Float64x2Compare(cmp->kind());
        VecValue* a = Pair(left);
        VecValue* b = Pair(right);
        mask_lo_ = Op(kind, {a->lo, b->lo});
        mask_hi_ = Op(kind, {a->hi, b->hi});
      }
    }
  }
  Definition* next = Emit(new (zone_) BinaryInt64OpInstr(
      Token::kADD, new (zone_) Value(vi_), new (zone_) Value(Int(2 * lanes_)),
      DeoptId::kNone));
  vi_->SetInputAt(1, new (zone_) Value(next));
  next->AddInputUse(vi_->InputAt(1));
  vi_next_ = next;
  // Raya (SP-022).
  for (Reduction* r : reductions_) {
    r->acc_lo->SetInputAt(1, new (zone_) Value(r->next_lo));
    r->next_lo->AddInputUse(r->acc_lo->InputAt(1));
    r->acc_hi->SetInputAt(1, new (zone_) Value(r->next_hi));
    r->next_hi->AddInputUse(r->acc_hi->InputAt(1));
  }
  vbody_end_ = vbody;
  vexit_ = vexit;
  backedge_ = header_->PredecessorAt(1 - pre_);
  auto* back = new (zone_) GotoInstr(vheader, DeoptId::kNone);
  cursor_->AppendInstruction(back);
  vbody->set_last_instruction(back);

  // The scalar loop starts where the vector loop stopped. Raya (SP-022):
  // with each reduction's vector result.
  cursor_ = vexit;
  for (Reduction* r : reductions_) {
    EmitReductionResult(r);
  }
  auto* to_scalar = new (zone_) GotoInstr(header_, DeoptId::kNone);
  cursor_->AppendInstruction(to_scalar);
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
  // Raya (SP-022).
  for (Reduction* r : reductions_) {
    SetPhiInputs(r->acc_lo, preheader_, r->identity, r->next_lo);
    SetPhiInputs(r->acc_hi, preheader_, r->identity, r->next_hi);
    SetPhiInputs(r->phi, vexit_, r->result, r->step);
  }
  ASSERT(backedge_ != nullptr);
}

bool VectorizeLoops(FlowGraph* flow_graph) {
  const LoopHierarchy& loops = flow_graph->GetLoopHierarchy();
  GrowableArray<RayaLoopTransform*> todo;
  for (BlockEntryInstr* header : loops.headers()) {
    auto* v = new (flow_graph->zone())
        LoopVectorizer(flow_graph, header->loop_info());
    if (v->Analyze()) {
      todo.Add(v);
    } else if (RayaLoopTransform* t =
                   RayaAnalyzeIntLoop(flow_graph, header->loop_info())) {
      // Raya (SP-034): an integer loop.
      todo.Add(t);
    }
  }
  return RayaApplyLoopTransforms(flow_graph, todo);
}

}  // namespace

#if defined(TARGET_ARCH_ARM64)
// Raya (SP-034).
bool RayaSimdIntDotUsable() {
  if (!FLAG_raya_simd_dotprod) return false;
  static const bool usable = UsableFeature(ArmFeature::kDotProd);
  return usable;
}
#else
// Raya (SP-034): byte dot products lower to PMADDWD (SSE2) or VNNI.
bool RayaSimdIntDotUsable() {
  return true;
}
#endif

#if defined(TARGET_ARCH_ARM64)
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

#else  // defined(TARGET_ARCH_X64)

bool RayaSimd::TryReplaceStaticCall(FlowGraph* flow_graph,
                                  ForwardInstructionIterator* iterator,
                                  StaticCallInstr* call) {
  return false;
}

bool RayaSimd::Optimize(FlowGraph* flow_graph) {
  // Raya (SP-034): the integer loop vectoriser, SSE4.1 lanes; Raya (SP-040):
  // float64 loops in RayaVec registers (XMM / YMM / ZMM by
  // --raya-simd-x64-isa).
  if (FLAG_raya_simd && FLAG_raya_simd_vectorize &&
      FlowGraphCompiler::SupportsUnboxedSimd128() &&
      CompilerState::Current().is_aot() && !flow_graph->IsCompiledForOsr()) {
    return VectorizeLoops(flow_graph);
  }
  return false;
}

#endif  // defined(TARGET_ARCH_ARM64)

#else  // defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)

bool RayaSimd::TryReplaceStaticCall(FlowGraph* flow_graph,
                                  ForwardInstructionIterator* iterator,
                                  StaticCallInstr* call) {
  return false;
}

bool RayaSimd::Optimize(FlowGraph* flow_graph) {
  return false;
}

#endif  // defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_X64)

}  // namespace dart
