// Raya (SP-005, #1099 VL8): typed-data element addressing (AOT). Raya is
// SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md and
// raya_addressing.h.

#include "vm/compiler/backend/raya_addressing.h"

#include "vm/compiler/backend/il.h"
#include "vm/compiler/compiler_state.h"
#include "vm/flags.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_typed_data_addressing,
            true,
            "Raya: share view payload loads and element addresses between the "
            "typed-data accesses of one record, with constant displacements "
            "(AOT).");
DEFINE_FLAG(bool,
            trace_raya_addressing,
            false,
            "Raya: trace the typed-data addressing pass.");

namespace {

#define TRACE(...)                                                             \
  do {                                                                         \
    if (FLAG_trace_raya_addressing) THR_Print(__VA_ARGS__);                    \
  } while (0)

// Coefficients and displacements beyond these are left alone: records are
// far smaller, and every product below stays far from int64 overflow.
constexpr int64_t kMaxDisplacement = static_cast<int64_t>(1) << 20;
// CalculateElementAddress scales its index by at most 16.
constexpr int64_t kMaxScale = 16;
constexpr intptr_t kMaxDepth = 8;

LoadFieldInstr* AsPayloadLoad(Definition* def) {
  auto* const load = def->AsLoadField();
  if (load == nullptr) return nullptr;
  if (!load->slot().IsIdentical(Slot::PointerBase_data())) return nullptr;
  if (load->representation() != kUntagged) return nullptr;
  return load;
}

bool IsIntConstant(Definition* def, int64_t* value) {
  auto* const constant = def->AsConstant();
  if (constant == nullptr || !constant->value().IsInteger()) return false;
  *value = Integer::Cast(constant->value()).Value();
  return true;
}

bool IsAddOrSub(Definition* def) {
  auto* const op = def->AsBinaryInt64Op();
  return op != nullptr &&
         (op->op_kind() == Token::kADD || op->op_kind() == Token::kSUB);
}

bool IsElementScale(int64_t bytes) {
  return bytes > 0 && bytes <= kMaxScale && Utils::IsPowerOfTwo(bytes);
}

// An access's index as constant + sum(coeff[i] * term[i]), with at most two
// int64 terms. Built by distributing constant shifts and multiplies over
// additions; int64 arithmetic wraps, so this sum (times the access's scale)
// is the original address bit for bit.
class Linear : public ValueObject {
 public:
  explicit Linear(intptr_t scale) : scale_(scale) {}

  bool Add(Definition* def, int64_t mult, intptr_t depth) {
    // Look through redefinitions: a checked index (GenericCheckBound) is the
    // same number. The check itself stays where it is, before its access.
    def = def->OriginalDefinition();
    if (depth > kMaxDepth || mult > kMaxDisplacement ||
        mult < -kMaxDisplacement) {
      return false;
    }
    int64_t k = 0;
    if (IsIntConstant(def, &k)) {
      if (k > kMaxDisplacement || k < -kMaxDisplacement) return false;
      constant_ += mult * k;
      return constant_ <= kMaxDisplacement && constant_ >= -kMaxDisplacement;
    }
    if (auto* const op = def->AsBinaryInt64Op()) {
      Definition* const left = op->left()->definition();
      Definition* const right = op->right()->definition();
      switch (op->op_kind()) {
        case Token::kADD:
          return Add(left, mult, depth + 1) && Add(right, mult, depth + 1);
        case Token::kSUB:
          return Add(left, mult, depth + 1) && Add(right, -mult, depth + 1);
        case Token::kSHL:
        case Token::kMUL: {
          Definition* other = left;
          if (!IsIntConstant(right, &k)) {
            if (op->op_kind() == Token::kSHL || !IsIntConstant(left, &k)) {
              break;
            }
            other = right;
          }
          if (op->op_kind() == Token::kSHL) {
            if (k < 0 || k > 20) break;
            k = static_cast<int64_t>(1) << k;
          }
          if (k <= 0 || k > kMaxDisplacement) break;
          // Descend while the scaled operand can still be an element
          // address's index, or to distribute over (x + c) so c reaches the
          // displacement. Otherwise the product is a term of its own: `i << 3`
          // stays one term for every field of a 32-byte record.
          if (IsElementScale(mult * k * scale_) || IsAddOrSub(other)) {
            return Add(other, mult * k, depth + 1);
          }
          break;
        }
        default:
          break;
      }
    }
    return AddTerm(def, mult);
  }

  int64_t constant() const { return constant_; }
  intptr_t count() const { return count_; }
  Definition* term(intptr_t i) const { return terms_[i]; }
  int64_t bytes(intptr_t i) const { return coeffs_[i] * scale_; }

 private:
  bool AddTerm(Definition* def, int64_t mult) {
    if (def->representation() != kUnboxedIntPtr) return false;
    for (intptr_t i = 0; i < count_; i++) {
      if (terms_[i] == def) {
        coeffs_[i] += mult;
        return true;
      }
    }
    if (count_ == 2) return false;
    terms_[count_] = def;
    coeffs_[count_] = mult;
    count_++;
    return true;
  }

  const intptr_t scale_;
  intptr_t count_ = 0;
  Definition* terms_[2] = {};
  int64_t coeffs_[2] = {};
  int64_t constant_ = 0;
};

class RayaAddressingPass : public ValueObject {
 public:
  explicit RayaAddressingPass(FlowGraph* flow_graph)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        payloads_(zone_, 4),
        addresses_(zone_, 8) {}

  bool Run() {
    for (BlockIterator block_it = flow_graph_->reverse_postorder_iterator();
         !block_it.Done(); block_it.Advance()) {
      BlockEntryInstr* const block = block_it.Current();
      // Unsafe untagged pointers never leave their block.
      Clear();
      for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
        Instruction* const current = it.Current();
        if (current->CanTriggerGC()) {
          // A GC may move every payload: nothing defined before this point
          // may be used after it.
          Clear();
          continue;
        }
        Access access;
        if (Access::Of(current, &access)) Rewrite(access);
      }
    }
    if (changed_) {
      TRACE("RayaAddressing %s: %" Pd " accesses, %" Pd
            " element addresses, %" Pd " payload loads and %" Pd
            " index operations removed\n",
            flow_graph_->function().ToFullyQualifiedCString(), rewritten_,
            addresses_made_, payloads_removed_, indices_removed_);
    }
    return changed_;
  }

 private:
  // A LoadIndexed or StoreIndexed of typed data through an untagged payload.
  struct Access {
    Instruction* instr = nullptr;
    Value* array = nullptr;
    Value* index = nullptr;
    intptr_t scale = 0;

    static bool Of(Instruction* instr, Access* out) {
      bool index_unboxed = false;
      intptr_t cid = kIllegalCid;
      if (auto* const load = instr->AsLoadIndexed()) {
        *out = {instr, load->array(), load->index(), load->index_scale()};
        index_unboxed = load->index_unboxed();
        cid = load->class_id();
      } else if (auto* const store = instr->AsStoreIndexed()) {
        *out = {instr, store->array(), store->index(), store->index_scale()};
        index_unboxed = store->index_unboxed();
        cid = store->class_id();
      } else {
        return false;
      }
      return IsTypedDataBaseClassId(cid) && index_unboxed &&
             IsElementScale(out->scale) &&
             out->array->definition()->representation() == kUntagged;
    }
  };

  // How an access is addressed: payload of [object] (or the untagged [object]
  // itself) + x_bytes * x + offset, and the displacement c in elements.
  struct Plan {
    Definition* object = nullptr;
    InnerPointerAccess inner = InnerPointerAccess::kNotUntagged;
    Definition* x = nullptr;
    int64_t x_bytes = 0;
    Definition* offset = nullptr;  // nullptr: 0.
    int64_t c = 0;

    bool SameAddress(const Plan& o) const {
      return object == o.object && inner == o.inner && x == o.x &&
             x_bytes == o.x_bytes && offset == o.offset;
    }
  };

  struct ElementAddress {
    Plan plan;
    CalculateElementAddressInstr* address;
  };

  static bool MakePlan(const Access& access, Plan* plan) {
    Definition* const base = access.array->definition();
    if (LoadFieldInstr* const load = AsPayloadLoad(base)) {
      plan->object = load->instance()->definition();
      plan->inner = load->loads_inner_pointer();
    } else {
      plan->object = base;
    }
    Linear linear(access.scale);
    if (!linear.Add(access.index->definition(), 1, 0) || linear.count() == 0) {
      return false;
    }
    // x is the term scaled by a power of two of at most 16 bytes, offset (a
    // view's offset in bytes, say) the term with one byte per unit.
    Definition* x = linear.term(0);
    int64_t x_bytes = linear.bytes(0);
    Definition* offset = nullptr;
    if (linear.count() == 2) {
      Definition* y = linear.term(1);
      int64_t y_bytes = linear.bytes(1);
      if (x_bytes == 1 && y_bytes == 1) {
        // One canonical order for equal sums.
        if (y->ssa_temp_index() < x->ssa_temp_index()) {
          Definition* const t = x;
          x = y;
          y = t;
        }
      } else if (x_bytes == 1) {
        Definition* const t = x;
        x = y;
        y = t;
        const int64_t tb = x_bytes;
        x_bytes = y_bytes;
        y_bytes = tb;
      }
      if (y_bytes != 1) return false;
      offset = y;
    }
    if (!IsElementScale(x_bytes)) return false;
    plan->x = x;
    plan->x_bytes = x_bytes;
    plan->offset = offset;
    plan->c = linear.constant();
    return true;
  }

  // Whether a later access in this GC-free stretch of the block can share
  // [plan]'s element address.
  static bool SharedLater(Instruction* from, const Plan& plan) {
    for (Instruction* instr = from->next();
         instr != nullptr && !instr->IsBlockEntry() && !instr->CanTriggerGC();
         instr = instr->next()) {
      Access access;
      Plan other;
      if (Access::Of(instr, &access) && MakePlan(access, &other) &&
          other.SameAddress(plan)) {
        return true;
      }
    }
    return false;
  }

  void Clear() {
    payloads_.Clear();
    addresses_.Clear();
  }

  // The payload to address [base] through: the first load of the same
  // object's payload in this GC-free stretch of the block, or [base].
  Definition* CanonicalBase(Definition* base) {
    LoadFieldInstr* const load = AsPayloadLoad(base);
    if (load == nullptr) return base;
    Definition* const object = load->instance()->definition();
    for (LoadFieldInstr* earlier : payloads_) {
      if (earlier->instance()->definition() == object &&
          earlier->loads_inner_pointer() == load->loads_inner_pointer()) {
        return earlier;
      }
    }
    payloads_.Add(load);
    return load;
  }

  void Rewrite(const Access& access) {
    Definition* const old_base = access.array->definition();
    Definition* const old_index = access.index->definition();
    Definition* const base = CanonicalBase(old_base);
    if (base != old_base) {
      access.array->BindTo(base);
      changed_ = true;
    }

    Plan plan;
    if (MakePlan(access, &plan)) {
      CalculateElementAddressInstr* address = nullptr;
      for (const ElementAddress& e : addresses_) {
        if (e.plan.SameAddress(plan)) {
          address = e.address;
          break;
        }
      }
      // An element address of its own pays only when it absorbs arithmetic:
      // a displacement, an offset term, or later accesses that share it.
      // A lone a[x] keeps its scaled-index addressing.
      if (address == nullptr && (plan.c != 0 || plan.offset != nullptr ||
                                 SharedLater(access.instr, plan))) {
        Definition* const offset_def =
            plan.offset != nullptr
                ? plan.offset
                : flow_graph_->GetConstant(Object::smi_zero(), kUnboxedIntPtr);
        address = new (zone_) CalculateElementAddressInstr(
            new (zone_) Value(base), new (zone_) Value(plan.x), plan.x_bytes,
            new (zone_) Value(offset_def));
        flow_graph_->InsertBefore(access.instr, address, /*env=*/nullptr,
                                  FlowGraph::kValue);
        addresses_.Add({plan, address});
        addresses_made_++;
      }
      if (address != nullptr) {
        access.array->BindTo(address);
        access.index->BindTo(flow_graph_->GetConstant(
            Smi::ZoneHandle(zone_, Smi::New(plan.c)), kUnboxedIntPtr));
        rewritten_++;
        changed_ = true;
      }
    }

    // The access's own payload load and index arithmetic are dead now unless
    // something else uses them.
    if (old_base != base && !old_base->HasUses() &&
        AsPayloadLoad(old_base) != nullptr) {
      old_base->RemoveFromGraph();
      payloads_removed_++;
    }
    RemoveIfDead(old_index, 0);
  }

  // Removes [def] when it is index arithmetic nothing uses any more, and then
  // the arithmetic under it that only it used.
  void RemoveIfDead(Definition* def, intptr_t depth) {
    if (depth > kMaxDepth) return;
    auto* const op = def->AsBinaryInt64Op();
    if (op == nullptr || op->HasUses() || op->previous() == nullptr) return;
    Definition* const left = op->left()->definition();
    Definition* const right = op->right()->definition();
    op->RemoveFromGraph();
    indices_removed_++;
    RemoveIfDead(left, depth + 1);
    RemoveIfDead(right, depth + 1);
  }

  FlowGraph* const flow_graph_;
  Zone* const zone_;
  GrowableArray<LoadFieldInstr*> payloads_;
  GrowableArray<ElementAddress> addresses_;
  bool changed_ = false;
  intptr_t rewritten_ = 0;
  intptr_t addresses_made_ = 0;
  intptr_t payloads_removed_ = 0;
  intptr_t indices_removed_ = 0;
};

}  // namespace

bool RayaAddressing::Optimize(FlowGraph* flow_graph) {
#if defined(TARGET_ARCH_IS_64_BIT)
  if (!FLAG_raya_typed_data_addressing) return false;
  if (!CompilerState::Current().is_aot()) return false;
  RayaAddressingPass pass(flow_graph);
  return pass.Run();
#else
  return false;
#endif
}

}  // namespace dart
