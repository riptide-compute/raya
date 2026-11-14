// Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Splart (SP-011/SP-012/SP-013, Splorbird): applying an iOS code-push patch.
//
//   1. Load the bytecode in patch mode (bytecode_reader.cc): libraries the
//      release has are merged (so `_private` names resolve with the release's
//      keys), release classes keep their layout, functions named like release
//      functions become replacements, others are added. Malformed input or a
//      reference the release can't resolve is an error, never a crash.
//   2. Verify every loaded bytecode (SP-013): opcodes, operand ranges, jump
//      targets, constant pool kinds, no native or FFI calls, no VM-internal
//      opcodes, and bind direct calls to unboxed AOT methods to their boxed
//      forwarders.
//   3. Check every replacement against its release function (kind, static,
//      parameter shape).
//   4. Redirect, all or nothing: the Function's entry points move to the
//      InterpretCall stub (static and devirtualized call sites compiled with
//      --splorbird-patchable-calls, tear-offs, switchable calls), and for
//      instance methods every dispatch-table entry of the old code moves to a
//      prebuilt trampoline (SP-011). Functions with unboxed conventions are
//      adapted by InterpretCall (SP-012).
//
// No machine code is created, written or made executable.

#include "vm/splorbird.h"

#include "platform/utils.h"
#include "vm/dart_entry.h"
#include "vm/dispatch_table.h"
#include "vm/heap/safepoint.h"
#include "vm/isolate.h"
#include "vm/longjump.h"
#include "vm/object_store.h"
#include "vm/os.h"
#include "vm/stub_code.h"
#include "vm/thread.h"
#include "vm/timeline.h"

#if defined(DART_DYNAMIC_MODULES)
#include "vm/bytecode_reader.h"
#include "vm/constants_kbc.h"
#include "vm/interpreter.h"
#include "vm/stack_frame_kbc.h"
#endif

namespace dart {

#if defined(DART_DYNAMIC_MODULES)

// ---------------------------------------------------------------------------
// Bytecode verifier (SP-013).

// The unboxed convention gen_snapshot recorded for [function] (see
// Precompiler::RetainSplorbirdFunctions), -1 when it takes boxed values, -2
// when it is unboxed in a way InterpretCall can't adapt.
static intptr_t ConventionOf(FunctionPtr function) {
  const ArrayPtr table = IsolateGroup::Current()
                             ->object_store()
                             ->splorbird_unboxed_conventions();
  if (table == Array::null()) return -1;
  const intptr_t n = Smi::Value(table->untag()->length());
  for (intptr_t i = 0; i + 1 < n; i += 2) {
    if (table->untag()->element(i) == function) {
      return Smi::Value(Smi::RawCast(table->untag()->element(i + 1)));
    }
  }
  return -1;
}

namespace {

enum OperandKind : uint8_t { k___, kNum, kLit, kReg, kXeg, kTgt };
enum Encoding : uint8_t { kE0, kEA, kED, kEX, kET, kEA_E, kEA_Y, kED_F, kEA_B_C };

struct OpInfo {
  bool allowed;
  Encoding encoding;
  OperandKind op1, op2, op3;
};

#define SPLORBIRD_ENC_0 kE0
#define SPLORBIRD_ENC_A kEA
#define SPLORBIRD_ENC_D kED
#define SPLORBIRD_ENC_X kEX
#define SPLORBIRD_ENC_T kET
#define SPLORBIRD_ENC_A_E kEA_E
#define SPLORBIRD_ENC_A_Y kEA_Y
#define SPLORBIRD_ENC_D_F kED_F
#define SPLORBIRD_ENC_A_B_C kEA_B_C
#define SPLORBIRD_OP____ k___
#define SPLORBIRD_OP_num kNum
#define SPLORBIRD_OP_lit kLit
#define SPLORBIRD_OP_reg kReg
#define SPLORBIRD_OP_xeg kXeg
#define SPLORBIRD_OP_tgt kTgt
#define SPLORBIRD_ALLOWED_ORDN true
#define SPLORBIRD_ALLOWED_WIDE true
#define SPLORBIRD_ALLOWED_RESV false

// Only public bytecodes; VMInternal_* and reserved slots are rejected.
const OpInfo kOpInfo[] = {
#define PUBLIC_OP(name, encoding, kind, op1, op2, op3)                         \
  {SPLORBIRD_ALLOWED_##kind, SPLORBIRD_ENC_##encoding, SPLORBIRD_OP_##op1,     \
   SPLORBIRD_OP_##op2, SPLORBIRD_OP_##op3},
    PUBLIC_KERNEL_BYTECODES_LIST(PUBLIC_OP)
#undef PUBLIC_OP
};
constexpr intptr_t kNumPublicOps = sizeof(kOpInfo) / sizeof(kOpInfo[0]);

class Verifier {
 public:
  explicit Verifier(Zone* zone)
      : zone_(zone),
        seen_(GrowableObjectArray::Handle(zone, GrowableObjectArray::New())) {}

  // Returns nullptr when [function]'s bytecode (and its closures') is valid.
  const char* Verify(const Function& function) {
    if (!function.HasBytecode()) return nullptr;
    // Accessors and dispatchers run bytecode the VM made, not the patch's.
    if (function.IsDispatcherOrImplicitAccessor() ||
        function.IsMethodExtractor()) {
      return nullptr;
    }
    for (intptr_t i = 0; i < seen_.Length(); i++) {
      if (seen_.At(i) == function.ptr()) return nullptr;
    }
    seen_.Add(function);
    const auto& bytecode = Bytecode::Handle(zone_, function.GetBytecode());
    const auto& pool = ObjectPool::Handle(zone_, bytecode.object_pool());
    const auto* const start =
        reinterpret_cast<const KBCInstr*>(bytecode.PayloadStart());
    const intptr_t size = bytecode.Size();
    const intptr_t pool_length = pool.IsNull() ? 0 : pool.Length();
    if (size <= 0) return Fail(function, "empty bytecode");
    count_++;

    // Pass 1: instruction boundaries, opcodes, frame size.
    auto* boundary = zone_->Alloc<bool>(size + 1);
    memset(boundary, 0, size + 1);
    intptr_t locals = 0;
    KernelBytecode::Opcode last = KernelBytecode::kTrap;
    for (intptr_t pc = 0; pc < size;) {
      const auto op = KernelBytecode::DecodeOpcode(start + pc);
      if (op >= kNumPublicOps || !kOpInfo[op].allowed) {
        return Fail(function, "opcode %d at %" Pd " is not allowed",
                    static_cast<int>(op), pc);
      }
      const intptr_t len = KernelBytecode::kInstructionSize[op];
      if (len <= 0 || pc + len > size) {
        return Fail(function, "truncated instruction at %" Pd, pc);
      }
      boundary[pc] = true;
      const KBCInstr* instr = start + pc;
      switch (op) {
        case KernelBytecode::kEntry:
        case KernelBytecode::kEntry_Wide:
        case KernelBytecode::kFrame:
        case KernelBytecode::kFrame_Wide:
          locals += KernelBytecode::DecodeD(instr);
          break;
        case KernelBytecode::kEntryOptional:
        case KernelBytecode::kEntrySuspendable:
          locals += KernelBytecode::DecodeA(instr) +
                    KernelBytecode::DecodeB(instr) +
                    KernelBytecode::DecodeC(instr);
          break;
        // A patch never reaches native code the release doesn't call itself
        // (docs: App Store 2.5.2 policy; the release's own AOT code still
        // makes its native and FFI calls).
        case KernelBytecode::kExternalCall:
        case KernelBytecode::kExternalCall_Wide:
          return Fail(function, "native call at %" Pd, pc);
        case KernelBytecode::kFfiCall:
        case KernelBytecode::kFfiCall_Wide:
          return Fail(function, "FFI call at %" Pd, pc);
        default:
          break;
      }
      last = op;
      pc += len;
    }
    boundary[size] = true;
    switch (last) {
      case KernelBytecode::kReturnTOS:
      case KernelBytecode::kJump:
      case KernelBytecode::kJump_Wide:
      case KernelBytecode::kThrow:
      case KernelBytecode::kTrap:
        break;
      default:
        return Fail(function, "falls off the end (last opcode %s)",
                    KernelBytecode::NameOf(last));
    }
    const intptr_t max_slot =
        locals + function.NumParameters() + kKBCDartFrameFixedSize + 8;

    // Pass 2: operands.
    auto& entry = Object::Handle(zone_);
    for (intptr_t pc = 0; pc < size;
         pc += KernelBytecode::kInstructionSize[KernelBytecode::DecodeOpcode(
             start + pc)]) {
      const KBCInstr* instr = start + pc;
      const auto op = KernelBytecode::DecodeOpcode(instr);
      const OpInfo& info = kOpInfo[op];
      int64_t ops[3] = {0, 0, 0};
      switch (info.encoding) {
        case kE0:
          break;
        case kEA:
          ops[0] = KernelBytecode::DecodeA(instr);
          break;
        case kED:
          ops[0] = KernelBytecode::DecodeD(instr);
          break;
        case kEX:
          ops[0] = KernelBytecode::DecodeX(instr);
          break;
        case kET:
          ops[0] = KernelBytecode::DecodeT(instr);
          break;
        case kEA_E:
          ops[0] = KernelBytecode::DecodeA(instr);
          ops[1] = KernelBytecode::DecodeE(instr);
          break;
        case kEA_Y:
          ops[0] = KernelBytecode::DecodeA(instr);
          ops[1] = KernelBytecode::DecodeY(instr);
          break;
        case kED_F:
          ops[0] = KernelBytecode::DecodeD(instr);
          ops[1] = KernelBytecode::DecodeF(instr);
          break;
        case kEA_B_C:
          ops[0] = KernelBytecode::DecodeA(instr);
          ops[1] = KernelBytecode::DecodeB(instr);
          ops[2] = KernelBytecode::DecodeC(instr);
          break;
      }
      const OperandKind kinds[3] = {info.op1, info.op2, info.op3};
      for (intptr_t k = 0; k < 3; k++) {
        const int64_t v = ops[k];
        switch (kinds[k]) {
          case kLit:
            if (v < 0 || v >= pool_length) {
              return Fail(function, "constant %" Pd64 " out of range at %" Pd,
                          v, pc);
            }
            break;
          case kReg:
            if (v < 0 || v >= max_slot) {
              return Fail(function, "local %" Pd64 " out of range at %" Pd, v,
                          pc);
            }
            break;
          case kXeg:
            if (v >= max_slot || v < -max_slot) {
              return Fail(function, "local %" Pd64 " out of range at %" Pd, v,
                          pc);
            }
            break;
          case kTgt:
            if (pc + v < 0 || pc + v > size || !boundary[pc + v]) {
              return Fail(function, "bad jump target at %" Pd, pc);
            }
            break;
          case kNum:
          case k___:
            break;
        }
      }
      // Calls: the target (and its arguments descriptor) are pool entries.
      if (info.encoding == kED_F) {
        const intptr_t kidx = ops[0];
        if (kidx < 0 || kidx + 1 >= pool_length) {
          return Fail(function, "call constant out of range at %" Pd, pc);
        }
        switch (op) {
          case KernelBytecode::kDirectCall:
          case KernelBytecode::kDirectCall_Wide:
          case KernelBytecode::kUncheckedDirectCall:
          case KernelBytecode::kUncheckedDirectCall_Wide:
          case KernelBytecode::kInterfaceCall:
          case KernelBytecode::kInterfaceCall_Wide:
          case KernelBytecode::kUncheckedInterfaceCall:
          case KernelBytecode::kUncheckedInterfaceCall_Wide:
          case KernelBytecode::kInstantiatedInterfaceCall:
          case KernelBytecode::kInstantiatedInterfaceCall_Wide: {
            if (pool.TypeAt(kidx) != ObjectPool::EntryType::kTaggedObject) {
              return Fail(function, "call target is not an object at %" Pd,
                          pc);
            }
            entry = pool.ObjectAt(kidx);
            if (!entry.IsFunction()) {
              return Fail(function, "call target is not a function at %" Pd,
                          pc);
            }
            if (op == KernelBytecode::kDirectCall ||
                op == KernelBytecode::kDirectCall_Wide ||
                op == KernelBytecode::kUncheckedDirectCall ||
                op == KernelBytecode::kUncheckedDirectCall_Wide) {
              if (Function::Cast(entry).is_abstract()) {
                return Fail(function, "direct call to abstract %s at %" Pd,
                            Function::Cast(entry).ToCString(), pc);
              }
              direct_calls_.Add(&ObjectPool::ZoneHandle(zone_, pool.ptr()));
              direct_call_indexes_.Add(kidx);
            }
            break;
          }
          default:
            break;
        }
        if (pool.TypeAt(kidx + 1) != ObjectPool::EntryType::kTaggedObject) {
          return Fail(function, "arguments descriptor missing at %" Pd, pc);
        }
        entry = pool.ObjectAt(kidx + 1);
        if (!entry.IsArray() && !entry.IsNull()) {
          return Fail(function, "bad arguments descriptor at %" Pd, pc);
        }
      }
      if (op == KernelBytecode::kAllocateClosure ||
          op == KernelBytecode::kAllocateClosure_Wide) {
        entry = pool.ObjectAt(ops[0]);
        if (!entry.IsFunction()) {
          return Fail(function, "closure constant at %" Pd, pc);
        }
        const char* error = Verify(Function::Cast(entry));
        if (error != nullptr) return error;
      }
    }
    return nullptr;
  }

  // Direct calls from bytecode to release functions with an unboxed
  // convention: bound to the boxed forwarder, or an error.
  const char* BindDirectCalls(const GrowableObjectArray& redirected,
                              intptr_t* rebound) {
    auto& target = Function::Handle(zone_);
    auto& boxed = Function::Handle(zone_);
    for (intptr_t i = 0; i < direct_calls_.length(); i++) {
      const ObjectPool& pool = *direct_calls_[i];
      const intptr_t kidx = direct_call_indexes_[i];
      target ^= pool.ObjectAt(kidx);
      if (ConventionOf(target.ptr()) == -1) continue;
      bool is_redirected = false;
      for (intptr_t j = 0; j < redirected.Length(); j += 2) {
        if (redirected.At(j) == target.ptr()) {
          is_redirected = true;
          break;
        }
      }
      if (is_redirected) continue;  // Runs as bytecode: boxed.
      boxed = Splorbird::BoxedTarget(zone_, target);
      if (boxed.IsNull()) {
        return OS::SCreate(zone_,
                           "calls %s, an AOT function with an unboxed calling "
                           "convention and no boxed entry (relink: the linker "
                           "interprets it)",
                           target.ToFullyQualifiedCString());
      }
      pool.SetObjectAt(kidx, boxed);
      (*rebound)++;
    }
    return nullptr;
  }

  intptr_t count() const { return count_; }

 private:
  const char* Fail(const Function& function, const char* format, ...)
      PRINTF_ATTRIBUTE(3, 4) {
    va_list args;
    va_start(args, format);
    const char* what = OS::VSCreate(zone_, format, args);
    va_end(args);
    return OS::SCreate(zone_, "%s: %s", function.ToFullyQualifiedCString(),
                       what);
  }

  Zone* zone_;
  const GrowableObjectArray& seen_;
  GrowableArray<const ObjectPool*> direct_calls_;
  GrowableArray<intptr_t> direct_call_indexes_;
  intptr_t count_ = 0;
};

const char* CheckReplacement(Zone* zone,
                             const Function& original,
                             const Function& replacement) {
  const char* why = nullptr;
  if (original.IsInterpreted() || original.HasBytecode()) {
    why = "it already runs bytecode (one patch per boot)";
  } else if (!original.HasCode()) {
    why = "it has no AOT code";
  } else if (!replacement.HasBytecode() && !replacement.is_abstract()) {
    why = "the replacement has no bytecode";
  } else if (original.kind() != replacement.kind()) {
    why = "its kind changed";
  } else if (original.is_static() != replacement.is_static()) {
    why = "static changed";
  } else if (original.num_fixed_parameters() !=
                 replacement.num_fixed_parameters() ||
             original.NumOptionalPositionalParameters() !=
                 replacement.NumOptionalPositionalParameters() ||
             original.NumOptionalNamedParameters() !=
                 replacement.NumOptionalNamedParameters() ||
             original.NumTypeParameters() != replacement.NumTypeParameters()) {
    why = "its parameters changed";
  } else if (original.HasOptionalNamedParameters()) {
    for (intptr_t i = original.num_fixed_parameters();
         i < original.NumParameters(); i++) {
      if (original.ParameterNameAt(i) != replacement.ParameterNameAt(i)) {
        why = "its named parameters changed";
        break;
      }
    }
  }
  if (why == nullptr && ConventionOf(original.ptr()) == -2) {
    why = "its unboxed calling convention can't be adapted";
  }
  if (why == nullptr) return nullptr;
  return OS::SCreate(zone, "can't replace %s: %s",
                     original.ToFullyQualifiedCString(), why);
}

}  // namespace

static intptr_t UnboxedMask(Thread* thread, FunctionPtr function) {
  const ArrayPtr table =
      thread->isolate_group()->object_store()->splorbird_unboxed_redirects();
  if (table == Array::null()) return -1;
  const intptr_t n = Smi::Value(table->untag()->length());
  for (intptr_t i = 0; i + 1 < n; i += 2) {
    if (table->untag()->element(i) == function) {
      return Smi::Value(Smi::RawCast(table->untag()->element(i + 1)));
    }
  }
  return -1;
}

uword Splorbird::InterpretUnboxed(FunctionPtr function_in,
                                  ArrayPtr argdesc_in,
                                  intptr_t argc,
                                  ObjectPtr* argv,
                                  Thread* thread) {
  const intptr_t mask = UnboxedMask(thread, function_in);
  RELEASE_ASSERT(mask >= 0);  // Redirect refuses functions it can't adapt.
  const intptr_t count = argc < 0 ? -argc : argc;
  auto arg_at = [&](intptr_t i) -> ObjectPtr* {
    return argc < 0 ? argv - i : argv + i;
  };
  HANDLESCOPE(thread);
  const auto& function = Function::Handle(function_in);
  const auto& argdesc = Array::Handle(argdesc_in);
  auto& args = Array::Handle();
  {
    TransitionGeneratedToVM transition(thread);
    const intptr_t type_args = ArgumentsDescriptor(argdesc).TypeArgsLen() > 0;
    args = Array::New(count);
    auto& value = Object::Handle();
    for (intptr_t i = 0; i < count; i++) {
      const intptr_t p = i - type_args;
      const intptr_t kind = p >= 0 ? (mask >> (2 * (p + 1))) & 3 : 0;
      if (kind == 1) {
        value = Integer::New(*reinterpret_cast<int64_t*>(arg_at(i)));
      } else if (kind == 2) {
        value = Double::New(*reinterpret_cast<double*>(arg_at(i)));
      } else {
        value = *arg_at(i);  // Read now: a GC above may have moved it.
      }
      args.SetAt(i, value);
    }
  }
  ObjectPtr result = Interpreter::Current()->Call(
      function.ptr(), argdesc.ptr(), count, nullptr, args.ptr(), thread);
  if (IsErrorClassId(result->GetClassId())) [[unlikely]] {
    const Error& error = Error::Handle(Error::RawCast(result));
    TransitionGeneratedToVM transition(thread);
    Exceptions::PropagateError(error);
  }
  switch (mask & 3) {
    case 1: {
      const auto& value = Object::Handle(result);
      return value.IsInteger() ? static_cast<uword>(Integer::Cast(value).Value())
                               : 0;
    }
    case 2: {
      const auto& value = Object::Handle(result);
      return value.IsDouble()
                 ? bit_cast<uword, double>(Double::Cast(value).value())
                 : 0;
    }
    default:
      return static_cast<uword>(result);
  }
}

FunctionPtr Splorbird::BoxedTarget(Zone* zone, const Function& target) {
  if (target.IsNull() || target.IsInterpreted() ||
      ConventionOf(target.ptr()) == -1) {
    return target.ptr();
  }
  if (target.is_static()) return Function::null();
  const auto& cls = Class::Handle(zone, target.Owner());
  const auto& name = String::Handle(
      zone, Function::CreateDynamicInvocationForwarderName(
                String::Handle(zone, target.name())));
  return cls.GetInvocationDispatcher(
      name, Array::null_array(), UntaggedFunction::kDynamicInvocationForwarder,
      /*create_if_absent=*/false);
}

ErrorPtr Splorbird::ApplyPatch(Thread* thread,
                               const ExternalTypedData& bytes,
                               Result* result) {
  TIMELINE_DURATION(thread, Isolate, "SplorbirdApplyPatch");
  Zone* zone = thread->zone();
  const int64_t start = OS::GetCurrentMonotonicMicros();
  auto* group = thread->isolate_group();
  auto& error = Error::Handle(zone);
  const auto& pairs =
      GrowableObjectArray::Handle(zone, GrowableObjectArray::New());
  const auto& functions =
      GrowableObjectArray::Handle(zone, GrowableObjectArray::New());
  const char* failure = nullptr;
  Verifier verifier(zone);

  // Integrity trailer (splorbird_link): "SPB1" and FNV-1a 64 of the payload.
  // The updater checks the signature; this catches a damaged file.
  const intptr_t total = bytes.LengthInBytes();
  if (total < 12) {
    return ApiError::New(
        String::Handle(String::New("Splorbird: patch rejected: too short")));
  }
  const intptr_t length = total - 12;
  uint8_t* payload = reinterpret_cast<uint8_t*>(malloc(length));
  uint64_t hash = 0xcbf29ce484222325ULL, expected = 0;
  {
    NoSafepointScope no_safepoint;
    const uint8_t* data = reinterpret_cast<const uint8_t*>(bytes.DataAddr(0));
    if (memcmp(data + length, "SPB1", 4) != 0) {
      free(payload);
      return ApiError::New(String::Handle(String::New(
          "Splorbird: patch rejected: not a Splorbird patch (no trailer)")));
    }
    for (intptr_t i = 0; i < length; i++) {
      hash = (hash ^ data[i]) * 0x100000001b3ULL;
      payload[i] = data[i];
    }
    for (intptr_t i = 0; i < 8; i++) {
      expected |= static_cast<uint64_t>(data[length + 4 + i]) << (8 * i);
    }
  }
  if (hash != expected) {
    free(payload);
    return ApiError::New(String::Handle(String::New(
        "Splorbird: patch rejected: payload hash mismatch (damaged)")));
  }
  const auto& binary = ExternalTypedData::Handle(
      zone, ExternalTypedData::New(kExternalTypedDataUint8ArrayCid, payload,
                                   length, Heap::kOld));
  binary.AddFinalizer(
      payload, [](void* /*isolate_data*/, void* peer) { free(peer); }, length);

  SafepointWriteRwLocker ml(thread, group->program_lock());
  {
    bytecode::BytecodeLoader loader(thread, binary);
    loader.SetSplorbirdPatchMode();
    LongJumpScope jump;
    if (DART_SETJMP(*jump.Set()) == 0) {
      loader.LoadBytecode();
      pairs.SetLength(0);
      for (intptr_t i = 0; i < loader.splorbird_pairs().Length(); i++) {
        pairs.Add(Object::Handle(zone, loader.splorbird_pairs().At(i)));
      }
      for (intptr_t i = 0; i < loader.splorbird_functions().Length(); i++) {
        functions.Add(
            Object::Handle(zone, loader.splorbird_functions().At(i)));
      }
      // Functions of classes the patch adds.
      auto& obj = Object::Handle(zone);
      auto& members = Array::Handle(zone);
      for (intptr_t i = 0; i < loader.pending_objects().Length(); i++) {
        obj = loader.pending_objects().At(i);
        if (!obj.IsClass()) continue;
        members = Class::Cast(obj).current_functions();
        for (intptr_t j = 0; j < members.Length(); j++) {
          functions.Add(Object::Handle(zone, members.At(j)));
        }
      }
    } else {
      error = thread->StealStickyError();
      if (error.IsNull()) {
        error = ApiError::New(
            String::Handle(String::New("Splorbird: patch rejected")));
      }
      return error.ptr();
    }
  }

  // SP-013: verify all bytecode before anything is redirected.
  auto& function = Function::Handle(zone);
  for (intptr_t i = 0; failure == nullptr && i < functions.Length(); i++) {
    function ^= functions.At(i);
    failure = verifier.Verify(function);
  }
  auto& original = Function::Handle(zone);
  auto& replacement = Function::Handle(zone);
  for (intptr_t i = 0; failure == nullptr && i < pairs.Length(); i += 2) {
    original ^= pairs.At(i);
    replacement ^= pairs.At(i + 1);
    failure = CheckReplacement(zone, original, replacement);
  }
  if (failure == nullptr) {
    failure = verifier.BindDirectCalls(pairs, &result->calls_rebound);
  }
  DispatchTable* table = group->dispatch_table();
  intptr_t instance_methods = 0;
  for (intptr_t i = 0; failure == nullptr && i < pairs.Length(); i += 2) {
    original ^= pairs.At(i);
    if (!original.is_static() && table != nullptr) instance_methods++;
  }
#if !defined(TARGET_ARCH_ARM64)
  if (failure == nullptr && instance_methods > 0) {
    failure = "instance methods are patchable on arm64 only";
  }
#endif
  if (failure == nullptr && table != nullptr &&
      instance_methods > DispatchTable::kSplorbirdSlots) {
    failure = OS::SCreate(zone, "%" Pd " replaced instance methods; at most %" Pd,
                          instance_methods, DispatchTable::kSplorbirdSlots);
  }
  if (failure != nullptr) {
    return ApiError::New(String::Handle(
        String::NewFormatted("Splorbird: patch rejected: %s", failure)));
  }

  // Redirect (cannot fail from here on).
  const auto& unboxed =
      GrowableObjectArray::Handle(zone, GrowableObjectArray::New());
  auto& argdesc = Array::Handle(zone);
  const uword trampolines =
      StubCode::SplorbirdTrampolines().EntryPoint();
#if defined(TARGET_ARCH_ARM64)
  const intptr_t kTrampolineSize = 8;  // movz + b, see the stub.
#else
  const intptr_t kTrampolineSize = 0;
#endif
  for (intptr_t i = 0; i < pairs.Length(); i += 2) {
    original ^= pairs.At(i);
    replacement ^= pairs.At(i + 1);
    const uword checked = original.SplorbirdEntryPoint();
    const uword unchecked = original.SplorbirdUncheckedEntryPoint();
    const intptr_t convention = ConventionOf(original.ptr());
    if (convention >= 0) {
      unboxed.Add(original);
      unboxed.Add(Smi::Handle(zone, Smi::New(convention)));
      result->unboxed_adapted++;
    }
    original.SplorbirdRedirectTo(replacement, convention >= 0);
    result->replaced++;
    if (!original.is_static() && table != nullptr) {
      // Table calls to methods without optional or type parameters don't
      // load an arguments descriptor; the trampoline supplies it.
      const bool needs_desc =
          !original.HasOptionalParameters() && !original.IsGeneric();
      if (needs_desc) {
        argdesc = ArgumentsDescriptor::NewBoxed(0, original.NumParameters());
      }
      const intptr_t slot = table->SplorbirdAllocateSlot(
          static_cast<uword>(original.ptr()),
          needs_desc ? static_cast<uword>(argdesc.ptr()) : 0);
      RELEASE_ASSERT(slot >= 0);
      result->table_entries += table->SplorbirdReplaceEntries(
          checked, unchecked, trampolines + slot * kTrampolineSize);
    }
  }
  result->added = functions.Length() - pairs.Length() / 2;
  if (unboxed.Length() > 0) {
    group->object_store()->set_splorbird_unboxed_redirects(
        Array::Handle(zone, Array::MakeFixedLength(unboxed)));
  }
  if (Interpreter* interpreter = Interpreter::Current()) {
    interpreter->ClearLookupCache();
  }
  result->verified_bytecodes = verifier.count();
  result->micros = OS::GetCurrentMonotonicMicros() - start;
  return Error::null();
}

#else  // !defined(DART_DYNAMIC_MODULES)

ErrorPtr Splorbird::ApplyPatch(Thread* thread,
                               const ExternalTypedData& bytes,
                               Result* result) {
  return ApiError::New(String::Handle(String::New(
      "Splorbird: this runtime was built without dart_dynamic_modules")));
}

#endif  // defined(DART_DYNAMIC_MODULES)

}  // namespace dart
