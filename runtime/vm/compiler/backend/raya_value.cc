// Raya (SP-002): value classes, `@pragma('raya:value')`, and records.
// Raya is SplitClub's fork of the Dart SDK; see RAYA_PATCHES.md.

#include "vm/compiler/backend/raya_value.h"

#include "vm/compiler/backend/il.h"
#include "vm/compiler/compiler_state.h"
#include "vm/compiler/runtime_api.h"
#include "vm/object.h"
#include "vm/resolver.h"
#include "vm/symbols.h"

namespace dart {

DEFINE_FLAG(bool,
            raya_value_phi_splitting,
            true,
            "Split phis of @pragma('raya:value') instances and records into "
            "field phis.");
DEFINE_FLAG(bool,
            raya_value_rematerialize,
            true,
            "Split @pragma('raya:value') and record phis that escape, "
            "re-allocating the value where it escapes.");
DEFINE_FLAG(bool,
            raya_value_records,
            true,
            "Treat records as values (they have no identity) in "
            "RayaValuePhiSplitting.");
DEFINE_FLAG(bool,
            raya_value_sink_escapes,
            true,
            "Re-allocate @pragma('raya:value') instances and records at their "
            "escapes when the allocation's own path doesn't escape.");
DEFINE_FLAG(int,
            raya_value_max_rounds,
            4,
            "Rounds of phi splitting (values of values need one per level).");
DEFINE_FLAG(bool,
            trace_raya_value,
            false,
            "Trace @pragma('raya:value') phi splitting and escape sinking.");

namespace {

// Set of phis keyed by address (PhiInstr::Hash() is unreachable).
struct PhiAddressTrait {
  typedef PhiInstr* Pair;
  typedef PhiInstr* Key;
  typedef PhiInstr* Value;
  static Key KeyOf(Pair kv) { return kv; }
  static Value ValueOf(Pair kv) { return kv; }
  static uword Hash(Key key) {
    return static_cast<uword>(reinterpret_cast<uintptr_t>(key) >> 3);
  }
  static bool IsKeyEqual(Pair kv, Key key) { return kv == key; }
};
using PhiSet = DirectChainedHashMap<PhiAddressTrait>;

// What a web or an allocation carries: a value class, or records of a shape.
struct ValueKind {
  intptr_t cid = kIllegalCid;
  intptr_t shape = -1;  // Records only: RecordShape::AsInt().

  bool IsValid() const { return cid != kIllegalCid; }
  bool IsRecord() const { return cid == kRecordCid; }
  bool operator==(const ValueKind& other) const {
    return cid == other.cid && shape == other.shape;
  }
  bool operator!=(const ValueKind& other) const { return !(*this == other); }
};

class Splitter : public ValueObject {
 public:
  explicit Splitter(FlowGraph* flow_graph)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        thread_(Thread::Current()),
        cls_(Class::Handle(zone_)) {}

  bool Run() {
    bool changed = false;
    if (FLAG_raya_value_phi_splitting) {
      for (intptr_t round = 0; round < FLAG_raya_value_max_rounds; round++) {
        if (!SplitRound()) break;
        changed = true;
      }
    }
    if (FLAG_raya_value_sink_escapes) {
      changed = SinkEscapes() || changed;
    }
    return changed;
  }

 private:
  bool SplitRound() {
    GrowableArray<PhiInstr*> phis;
    for (BlockIterator it = flow_graph_->reverse_postorder_iterator();
         !it.Done(); it.Advance()) {
      JoinEntryInstr* join = it.Current()->AsJoinEntry();
      if (join == nullptr || join->phis() == nullptr) continue;
      for (PhiIterator pit(join); !pit.Done(); pit.Advance()) {
        phis.Add(pit.Current());
      }
    }
    bool changed = false;
    for (PhiInstr* phi : phis) {
      if (done_.HasKey(phi) || phi->GetBlock() == nullptr) continue;
      changed = TrySplitWeb(phi) || changed;
    }
    return changed;
  }

  bool IsValueClass(intptr_t cid) {
    if (cid < kNumPredefinedCids) return false;
    cls_ = flow_graph_->isolate_group()->class_table()->At(cid);
    return !cls_.IsNull() && cls_.is_raya_value_class();
  }

  // The kind of a value-producing definition (an allocation or a constant),
  // or an invalid kind.
  ValueKind KindOf(Definition* def) {
    ValueKind kind;
    if (auto* alloc = def->AsAllocateObject()) {
      if (IsValueClass(alloc->cls().id())) kind.cid = alloc->cls().id();
    } else if (auto* rec = def->AsAllocateSmallRecord()) {
      if (FLAG_raya_value_records) {
        kind.cid = kRecordCid;
        kind.shape = rec->shape().AsInt();
      }
    } else if (auto* rec = def->AsAllocateRecord()) {
      if (FLAG_raya_value_records) {
        kind.cid = kRecordCid;
        kind.shape = rec->shape().AsInt();
      }
    } else if (auto* constant = def->AsConstant()) {
      const Object& value = constant->value();
      if (value.IsRecord()) {
        if (FLAG_raya_value_records) {
          kind.cid = kRecordCid;
          kind.shape = Record::Cast(value).shape().AsInt();
        }
      } else if (value.IsInstance() && !value.IsNull() &&
                 IsValueClass(value.GetClassId())) {
        kind.cid = value.GetClassId();
      }
    }
    return kind;
  }

  static intptr_t RecordFieldIndex(const Slot& slot) {
    return compiler::target::Record::field_index_at_offset(
        slot.offset_in_bytes());
  }

  // Whether [load] reads a field of a value of [kind].
  bool IsFieldLoad(LoadFieldInstr* load, const ValueKind& kind) {
    const Slot& slot = load->slot();
    if (kind.IsRecord()) {
      return slot.IsRecordField() &&
             RecordFieldIndex(slot) < RecordShape(kind.shape).num_fields();
    }
    if (!slot.IsDartField()) return false;
    const Field& field = slot.field();
    return field.is_final() && !field.is_late() && !field.is_static() &&
           field.Owner() ==
               flow_graph_->isolate_group()->class_table()->At(kind.cid);
  }

  // A value of [kind] can be re-allocated unobservably. Records always can.
  // A class can when the transformation can't be observed through `==`: it
  // declares its own `operator ==` (identity is unspecified for value
  // classes, as for numbers), it isn't generic, it extends Object, and every
  // field is final and not late. Fills [fields] with every field's slot.
  bool CanRematerialize(const ValueKind& kind,
                        GrowableArray<const Slot*>* fields) {
    fields->Clear();
    if (kind.IsRecord()) {
      const intptr_t n = RecordShape(kind.shape).num_fields();
      for (intptr_t i = 0; i < n; i++) {
        fields->Add(&Slot::GetRecordFieldSlot(
            thread_, compiler::target::Record::field_offset(i)));
      }
      return true;
    }
    cls_ = flow_graph_->isolate_group()->class_table()->At(kind.cid);
    if (cls_.NumTypeArguments() > 0) return false;
    const Class& super = Class::Handle(zone_, cls_.SuperClass());
    if (super.IsNull() || !super.IsObjectClass()) return false;
    const Function& eq = Function::Handle(
        zone_, Resolver::ResolveDynamicAnyArgs(zone_, cls_,
                                               Symbols::EqualOperator(),
                                               /*allow_add=*/false));
    if (eq.IsNull() || Class::Handle(zone_, eq.Owner()).IsObjectClass()) {
      return false;
    }
    const Array& all = Array::Handle(zone_, cls_.fields());
    Field& field = Field::Handle(zone_);
    for (intptr_t i = 0; i < all.Length(); i++) {
      field ^= all.At(i);
      if (field.is_static()) continue;
      if (!field.is_final() || field.is_late()) return false;
      fields->Add(&Slot::Get(field, &flow_graph_->parsed_function()));
    }
    return true;
  }

  // The value of [slot] in a value-producing definition, or nullptr if
  // unknown.
  Definition* FieldValue(Definition* input, const Slot& slot) {
    if (auto* constant = input->AsConstant()) {
      const Object& value = constant->value();
      if (value.IsRecord()) {
        if (!slot.IsRecordField()) return nullptr;
        const Object& field_value = Object::Handle(
            zone_, Record::Cast(value).FieldAt(RecordFieldIndex(slot)));
        return flow_graph_->GetConstant(field_value);
      }
      if (!slot.IsDartField()) return nullptr;
      const Instance& instance = Instance::Cast(value);
      const Object& field_value =
          Object::Handle(zone_, instance.GetField(slot.field()));
      return flow_graph_->GetConstant(field_value);
    }
    if (auto* rec = input->AsAllocateSmallRecord()) {
      if (!slot.IsRecordField()) return nullptr;
      const intptr_t index = RecordFieldIndex(slot);
      if (index >= rec->num_fields()) return nullptr;
      return rec->InputAt(index)->definition();
    }
    for (Value* use = input->input_use_list(); use != nullptr;
         use = use->next_use()) {
      auto* store = use->instruction()->AsStoreField();
      if (store != nullptr && store->is_initialization() &&
          use->use_index() == StoreFieldInstr::kInstancePos &&
          &store->slot() == &slot) {
        return store->value()->definition();
      }
    }
    return nullptr;
  }

  bool TrySplitWeb(PhiInstr* start) {
    // Collect the web: phis reachable through phi inputs and phi uses.
    GrowableArray<PhiInstr*> web;
    PhiSet in_web;
    GrowableArray<Definition*> inputs;
    GrowableArray<LoadFieldInstr*> loads;
    GrowableArray<const Slot*> slots;
    // Uses that need the instance itself (calls, stores, identical, ...).
    GrowableArray<Value*> escapes;
    ValueKind kind;
    bool ok = true;

    web.Add(start);
    in_web.Insert(start);
    for (intptr_t i = 0; i < web.length() && ok; i++) {
      PhiInstr* phi = web[i];
      for (intptr_t k = 0; k < phi->InputCount() && ok; k++) {
        Definition* def = phi->InputAt(k)->definition();
        if (auto* other = def->AsPhi()) {
          if (!in_web.HasKey(other)) {
            web.Add(other);
            in_web.Insert(other);
          }
          continue;
        }
        const ValueKind input_kind = KindOf(def);
        if (!input_kind.IsValid() || (kind.IsValid() && kind != input_kind)) {
          ok = false;
          break;
        }
        kind = input_kind;
        inputs.Add(def);
      }
      for (Value* use = phi->input_use_list(); use != nullptr && ok;
           use = use->next_use()) {
        Instruction* user = use->instruction();
        if (auto* other = user->AsPhi()) {
          if (!in_web.HasKey(other)) {
            web.Add(other);
            in_web.Insert(other);
          }
          continue;
        }
        if (auto* load = user->AsLoadField()) {
          loads.Add(load);
          continue;
        }
        if (FLAG_raya_value_rematerialize && !user->GetBlock()->InsideTryBlock()) {
          escapes.Add(use);
          continue;
        }
        ok = false;
      }
      for (Value* use = phi->env_use_list(); use != nullptr && ok;
           use = use->next_use()) {
        Instruction* user = use->instruction();
        if (user->GetBlock()->InsideTryBlock() ||
            user->ComputeCanDeoptimize() ||
            user->ComputeCanDeoptimizeAfterCall()) {
          ok = false;
        }
      }
    }
    for (PhiInstr* phi : web) done_.Insert(phi);
    if (!ok || !kind.IsValid()) return false;
    for (LoadFieldInstr* load : loads) {
      if (!IsFieldLoad(load, kind)) return false;
      bool seen = false;
      for (const Slot* s : slots) seen = seen || s == &load->slot();
      if (!seen) slots.Add(&load->slot());
    }
    if (escapes.length() > 0) {
      // Never re-allocate more often than the web's own allocations: the
      // escapes of each phi must not repeat without passing its join.
      for (PhiInstr* phi : web) {
        GrowableArray<BlockEntryInstr*> blocks;
        for (Value* use : escapes) {
          BlockEntryInstr* block = use->instruction()->GetBlock();
          if (use->definition() == phi && !blocks.Contains(block)) {
            blocks.Add(block);
          }
        }
        if (!EscapesAreExclusive(phi->block(), blocks)) return false;
      }
      // Re-allocating needs every field, not only the loaded ones.
      GrowableArray<const Slot*> all_fields;
      if (!CanRematerialize(kind, &all_fields)) return false;
      for (const Slot* slot : all_fields) {
        bool seen = false;
        for (const Slot* s : slots) seen = seen || s == slot;
        if (!seen) slots.Add(slot);
      }
    }

    // Every field must be known for every input.
    for (Definition* input : inputs) {
      for (const Slot* slot : slots) {
        if (FieldValue(input, *slot) == nullptr) return false;
      }
    }

    if (FLAG_trace_raya_value) {
      THR_Print("raya:value: splitting %" Pd " phis (%s), %" Pd " fields, %" Pd
                " loads, %" Pd " escapes in %s\n",
                web.length(), kind.IsRecord() ? "record" : "class",
                slots.length(), loads.length(), escapes.length(),
                flow_graph_->function().ToFullyQualifiedCString());
    }

    // One phi per (web phi, slot), created first, inputs filled after, so
    // cycles between web phis resolve.
    const intptr_t n = slots.length();
    GrowableArray<PhiInstr*> split(web.length() * n);
    for (PhiInstr* phi : web) {
      JoinEntryInstr* join = phi->block();
      for (intptr_t s = 0; s < n; s++) {
        auto* copy = new (zone_) PhiInstr(join, phi->InputCount());
        flow_graph_->AllocateSSAIndex(copy);
        copy->mark_alive();
        join->InsertPhi(copy);
        split.Add(copy);
      }
    }
    auto index_of = [&](PhiInstr* phi) {
      for (intptr_t i = 0; i < web.length(); i++) {
        if (web[i] == phi) return i;
      }
      UNREACHABLE();
      return intptr_t{-1};
    };
    for (intptr_t w = 0; w < web.length(); w++) {
      PhiInstr* phi = web[w];
      for (intptr_t s = 0; s < n; s++) {
        PhiInstr* copy = split[w * n + s];
        for (intptr_t k = 0; k < phi->InputCount(); k++) {
          Definition* def = phi->InputAt(k)->definition();
          Definition* field_value =
              def->IsPhi() ? split[index_of(def->AsPhi()) * n + s]
                           : FieldValue(def, *slots[s]);
          Value* value = new (zone_) Value(field_value);
          copy->SetInputAt(k, value);
          field_value->AddInputUse(value);
        }
      }
    }

    // Loads of the phis read the field phis.
    for (LoadFieldInstr* load : loads) {
      PhiInstr* phi = load->instance()->definition()->AsPhi();
      intptr_t s = 0;
      while (slots[s] != &load->slot()) s++;
      load->ReplaceUsesWith(split[index_of(phi) * n + s]);
      load->RemoveFromGraph();
    }

    // Where the instance escapes, allocate it from the field phis: once per
    // web phi and block, before the first escaping use in that block.
    GrowableArray<intptr_t> done_keys;  // w * block_count + block id
    GrowableArray<Definition*> done_allocs;
    const intptr_t block_count = flow_graph_->max_block_id() + 1;
    for (Value* use : escapes) {
      PhiInstr* phi = use->definition()->AsPhi();
      const intptr_t w = index_of(phi);
      BlockEntryInstr* block = use->instruction()->GetBlock();
      const intptr_t key = w * block_count + block->block_id();
      Definition* alloc = nullptr;
      for (intptr_t i = 0; i < done_keys.length(); i++) {
        if (done_keys[i] == key) alloc = done_allocs[i];
      }
      if (alloc == nullptr) {
        GrowableArray<Definition*> values(n);
        for (intptr_t s = 0; s < n; s++) values.Add(split[w * n + s]);
        alloc = Allocate(kind, FirstUseIn(block, phi, escapes), slots, values);
        done_keys.Add(key);
        done_allocs.Add(alloc);
      }
      use->BindTo(alloc);
    }

    // The web phis are now used only by each other and by environments that
    // EliminateEnvironments removes; bind those to null and drop the phis.
    for (PhiInstr* phi : web) {
      while (Value* use = phi->env_use_list()) {
        use->RemoveFromUseList();
        use->BindToEnvironment(flow_graph_->constant_null());
      }
    }
    for (PhiInstr* phi : web) phi->UnuseAllInputs();
    for (PhiInstr* phi : web) phi->block()->RemovePhi(phi);
    return true;
  }

  // The first instruction of [block] that uses [def] through [uses].
  static Instruction* FirstUseIn(BlockEntryInstr* block,
                                 Definition* def,
                                 const GrowableArray<Value*>& uses) {
    for (ForwardInstructionIterator it(block); !it.Done(); it.Advance()) {
      for (Value* use : uses) {
        if (use->definition() == def && use->instruction() == it.Current()) {
          return it.Current();
        }
      }
    }
    UNREACHABLE();
    return nullptr;
  }

  // Allocates a value of [kind] before [before], with [values][i] in
  // [slots][i]. [slots] holds every field of the value.
  Definition* Allocate(const ValueKind& kind,
                       Instruction* before,
                       const GrowableArray<const Slot*>& slots,
                       const GrowableArray<Definition*>& values) {
    const intptr_t n = slots.length();
    const intptr_t deopt_id = thread_->compiler_state().GetNextDeoptId();
    Definition* alloc = nullptr;
    bool needs_stores = true;
    if (kind.IsRecord()) {
      const RecordShape shape(kind.shape);
      const intptr_t num_fields = shape.num_fields();
      if (num_fields == 2 || num_fields == 3) {
        Value* in[3] = {nullptr, nullptr, nullptr};
        for (intptr_t s = 0; s < n; s++) {
          in[RecordFieldIndex(*slots[s])] = new (zone_) Value(values[s]);
        }
        alloc = new (zone_) AllocateSmallRecordInstr(
            InstructionSource(), shape, in[0], in[1], in[2], deopt_id);
        needs_stores = false;
      } else {
        alloc = new (zone_)
            AllocateRecordInstr(InstructionSource(), shape, deopt_id);
      }
    } else {
      const Class& cls = Class::ZoneHandle(
          zone_, flow_graph_->isolate_group()->class_table()->At(kind.cid));
      alloc = new (zone_)
          AllocateObjectInstr(InstructionSource(), cls, deopt_id);
    }
    flow_graph_->InsertBefore(before, alloc, before->env(), FlowGraph::kValue);
    if (needs_stores) {
      Instruction* prev = alloc;
      for (intptr_t s = 0; s < n; s++) {
        auto* store = new (zone_) StoreFieldInstr(
            *slots[s], new (zone_) Value(alloc), new (zone_) Value(values[s]),
            kEmitStoreBarrier, InstructionSource(),
            StoreFieldInstr::Kind::kInitializing);
        flow_graph_->InsertAfter(prev, store, nullptr, FlowGraph::kEffect);
        prev = store;
      }
    }
    if (FLAG_trace_raya_value) {
      THR_Print("raya:value: re-allocating %s before %s\n", alloc->ToCString(),
                before->ToCString());
    }
    return alloc;
  }

  // Escape sinking: see raya_value.h.
  bool SinkEscapes() {
    GrowableArray<Definition*> allocs;
    for (BlockIterator it = flow_graph_->reverse_postorder_iterator();
         !it.Done(); it.Advance()) {
      if (it.Current()->InsideTryBlock()) continue;
      for (ForwardInstructionIterator instr_it(it.Current()); !instr_it.Done();
           instr_it.Advance()) {
        Definition* def = instr_it.Current()->AsDefinition();
        if (def != nullptr && def->IsAllocation() && KindOf(def).IsValid()) {
          allocs.Add(def);
        }
      }
    }
    bool changed = false;
    for (Definition* alloc : allocs) {
      changed = TrySinkEscapes(alloc) || changed;
    }
    return changed;
  }

  bool TrySinkEscapes(Definition* alloc) {
    const ValueKind kind = KindOf(alloc);
    BlockEntryInstr* home = alloc->GetBlock();
    GrowableArray<Value*> escapes;
    for (Value* use = alloc->input_use_list(); use != nullptr;
         use = use->next_use()) {
      Instruction* user = use->instruction();
      if (auto* store = user->AsStoreField()) {
        if (use->use_index() == StoreFieldInstr::kInstancePos) {
          // Only the initializing stores, next to the allocation.
          if (store->is_initialization() && store->GetBlock() == home) continue;
          return false;
        }
      }
      if (auto* load = user->AsLoadField()) {
        if (IsFieldLoad(load, kind)) continue;
      }
      // A phi that wasn't split, or a use in the allocation's own block: the
      // allocation stays where it is.
      if (user->IsPhi() || user->GetBlock() == home ||
          user->GetBlock()->InsideTryBlock()) {
        return false;
      }
      escapes.Add(use);
    }
    if (escapes.is_empty()) return false;
    GrowableArray<BlockEntryInstr*> blocks;
    for (Value* use : escapes) {
      BlockEntryInstr* block = use->instruction()->GetBlock();
      if (!blocks.Contains(block)) blocks.Add(block);
    }
    if (!EscapesAreExclusive(home, blocks)) return false;
    GrowableArray<const Slot*> slots;
    if (!CanRematerialize(kind, &slots)) return false;
    GrowableArray<Definition*> values(slots.length());
    for (const Slot* slot : slots) {
      Definition* value = FieldValue(alloc, *slot);
      if (value == nullptr) return false;
      values.Add(value);
    }
    if (FLAG_trace_raya_value) {
      THR_Print("raya:value: sinking %s to %" Pd " escaping blocks in %s\n",
                alloc->ToCString(), blocks.length(),
                flow_graph_->function().ToFullyQualifiedCString());
    }
    for (BlockEntryInstr* block : blocks) {
      Definition* copy =
          Allocate(kind, FirstUseIn(block, alloc, escapes), slots, values);
      for (Value* use : escapes) {
        if (use->instruction()->GetBlock() == block) use->BindTo(copy);
      }
    }
    return true;
  }

  // No block of [blocks] reaches a block of [blocks] (itself included)
  // without passing [home]: every path re-allocates at most once per
  // allocation at [home], and never inside a loop that [home] isn't in.
  bool EscapesAreExclusive(BlockEntryInstr* home,
                           const GrowableArray<BlockEntryInstr*>& blocks) {
    constexpr intptr_t kBudget = 1024;
    for (BlockEntryInstr* start : blocks) {
      GrowableArray<BlockEntryInstr*> worklist;
      GrowableArray<BlockEntryInstr*> visited;
      Instruction* last = start->last_instruction();
      for (intptr_t i = 0; i < last->SuccessorCount(); i++) {
        worklist.Add(last->SuccessorAt(i));
      }
      while (!worklist.is_empty()) {
        BlockEntryInstr* block = worklist.RemoveLast();
        if (block == home || visited.Contains(block)) continue;
        if (blocks.Contains(block)) return false;
        if (visited.length() >= kBudget) return false;
        visited.Add(block);
        Instruction* block_last = block->last_instruction();
        for (intptr_t i = 0; i < block_last->SuccessorCount(); i++) {
          worklist.Add(block_last->SuccessorAt(i));
        }
      }
    }
    return true;
  }

  FlowGraph* flow_graph_;
  Zone* zone_;
  Thread* thread_;
  Class& cls_;
  PhiSet done_;
};

}  // namespace

bool RayaValuePhiSplitting::Optimize(FlowGraph* flow_graph) {
  if (!CompilerState::Current().is_aot()) return false;
  return Splitter(flow_graph).Run();
}

}  // namespace dart
