// Splart (SP-002): value classes, `@pragma('sc:value')`.
// Splart is SplitClub's fork of the Dart SDK; see SPLART_PATCHES.md.

#include "vm/compiler/backend/sc_value.h"

#include "vm/compiler/backend/il.h"
#include "vm/compiler/compiler_state.h"
#include "vm/object.h"
#include "vm/symbols.h"

namespace dart {

DEFINE_FLAG(bool,
            sc_value_phi_splitting,
            true,
            "Split phis of @pragma('sc:value') instances into field phis.");
DEFINE_FLAG(bool,
            trace_sc_value,
            false,
            "Trace @pragma('sc:value') phi splitting.");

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

class Splitter : public ValueObject {
 public:
  explicit Splitter(FlowGraph* flow_graph)
      : flow_graph_(flow_graph),
        zone_(flow_graph->zone()),
        thread_(Thread::Current()),
        pragma_name_(String::Handle(zone_, Symbols::New(thread_, "sc:value"))),
        cls_(Class::Handle(zone_)) {}

  bool Run() {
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

 private:
  // The class of a non-phi web input, or kIllegalCid.
  intptr_t InputCid(Definition* def) {
    if (auto* alloc = def->AsAllocateObject()) return alloc->cls().id();
    if (auto* constant = def->AsConstant()) {
      const Object& value = constant->value();
      if (value.IsInstance() && !value.IsNull()) return value.GetClassId();
    }
    return kIllegalCid;
  }

  bool IsValueClass(intptr_t cid) {
    auto* entry = value_class_cache_.Lookup(cid);
    if (entry != nullptr) return entry->value;
    cls_ = flow_graph_->isolate_group()->class_table()->At(cid);
    const bool result = !cls_.IsNull() &&
                        Library::FindPragma(thread_, /*only_core=*/false, cls_,
                                            pragma_name_);
    value_class_cache_.Insert({cid, result});
    return result;
  }

  // The value of [slot] in a non-phi web input, or nullptr if unknown.
  Definition* FieldValue(Definition* input, const Slot& slot) {
    if (auto* constant = input->AsConstant()) {
      const Instance& instance = Instance::Cast(constant->value());
      const Object& value =
          Object::Handle(zone_, instance.GetField(slot.field()));
      return flow_graph_->GetConstant(value);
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
    intptr_t cid = kIllegalCid;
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
        const intptr_t input_cid = InputCid(def);
        if (input_cid == kIllegalCid || (cid != kIllegalCid && cid != input_cid)) {
          ok = false;
          break;
        }
        cid = input_cid;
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
        auto* load = user->AsLoadField();
        if (load != nullptr && load->slot().IsDartField() &&
            load->slot().field().is_final() && !load->slot().field().is_late()) {
          loads.Add(load);
          bool seen = false;
          for (const Slot* s : slots) seen = seen || s == &load->slot();
          if (!seen) slots.Add(&load->slot());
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
    if (!ok || cid == kIllegalCid || !IsValueClass(cid)) return false;

    // Every loaded field must be known for every input.
    for (Definition* input : inputs) {
      for (const Slot* slot : slots) {
        if (slot->field().Owner() != Class::RawCast(
                flow_graph_->isolate_group()->class_table()->At(cid)) ||
            FieldValue(input, *slot) == nullptr) {
          return false;
        }
      }
    }

    if (FLAG_trace_sc_value) {
      THR_Print("sc:value: splitting %" Pd " phis, %" Pd " fields, %" Pd
                " loads in %s\n",
                web.length(), slots.length(), loads.length(),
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

  struct CidValue {
    intptr_t key;
    bool value;
  };
  struct CidTrait {
    typedef CidValue Pair;
    typedef intptr_t Key;
    typedef bool Value;
    static Key KeyOf(Pair kv) { return kv.key; }
    static Value ValueOf(Pair kv) { return kv.value; }
    static uword Hash(Key key) { return static_cast<uword>(key); }
    static bool IsKeyEqual(Pair kv, Key key) { return kv.key == key; }
  };

  FlowGraph* flow_graph_;
  Zone* zone_;
  Thread* thread_;
  const String& pragma_name_;
  Class& cls_;
  PhiSet done_;
  DirectChainedHashMap<CidTrait> value_class_cache_;
};

}  // namespace

bool ScValuePhiSplitting::Optimize(FlowGraph* flow_graph) {
  if (!FLAG_sc_value_phi_splitting || !CompilerState::Current().is_aot()) {
    return false;
  }
  return Splitter(flow_graph).Run();
}

}  // namespace dart
