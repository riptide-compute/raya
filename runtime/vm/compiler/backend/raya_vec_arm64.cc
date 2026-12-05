// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-040): RayaVec* on arm64. See raya_vec.h.
//
// Every register is a 16-byte Q register (two 64-bit lanes), so a Float64x8
// is four. NEON has each op as one instruction with the semantics raya_vec.h
// promises: FMIN / FMAX are math.min / math.max (NaN wins, -0.0 < 0.0),
// FCVTZS saturates with NaN -> 0, FRINTN rounds ties to even, FMLA and FMADD
// fuse. Two have no 2D form and go lane by lane through X16 / X17: a 64-bit
// multiply (MUL) and a gather (LDR after a bounds check per lane).

#include "vm/globals.h"  // Needed here to get TARGET_ARCH_ARM64.
#if defined(TARGET_ARCH_ARM64)

#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/locations.h"
#include "vm/compiler/backend/raya_vec.h"

#define __ compiler->assembler()->

namespace dart {

intptr_t RayaVec::MaxWidth() {
  return 16;
}

intptr_t RayaVec::ExtraFpuRegisters() {
  return 0;
}

bool RayaVec::Supported(RayaVecOpInstr::Op op, intptr_t width) {
  return width <= 16;
}

bool RayaVec::GatherSupported(intptr_t width) {
  return width == 16;
}

bool RayaVec::ConstOperandSupported(RayaVecOpInstr::Op op,
                                    intptr_t pos,
                                    intptr_t width) {
  return false;  // NEON has no memory operands; constants stay in registers
}

namespace {

// Raw NEON encodings (Vd bits 0-4, Vn 5-9, Vm 16-20).
enum : int32_t {
  kFmin2d = 0x4EE0F400,
  kFmls2d = 0x4EE0CC00,
  kBit = 0x6EA01C00,      // BIT Vd.16B, Vn.16B, Vm.16B
  kFmax2d = 0x4E60F400,
  kFrintn2d = 0x4E618800,
  kFcvtzs2d = 0x4EE1B800,
  kScvtf2d = 0x4E61D800,
  kNeg2d = 0x6EE0B800,
  kCmeq2d = 0x6EE08C00,
  kCmgt2d = 0x4EE03400,
  kFcmge2d = 0x6E60E400,
  kFaddpD = 0x7E70D800,   // FADDP Dd, Vn.2D
  kFminpD = 0x7EF0F800,   // FMINP Dd, Vn.2D
  kFmaxpD = 0x7E70F800,   // FMAXP Dd, Vn.2D
  kAddpD = 0x5EF1B800,    // ADDP Dd, Vn.2D
  kBic = 0x4E601C00,      // BIC Vd.16B, Vn.16B, Vm.16B
  kMvn = 0x6E205800,      // NOT Vd.16B, Vn.16B
};

void Neon(compiler::Assembler* a, int32_t op, VRegister d, VRegister n,
          VRegister m = V0) {
  a->EmitRayaNeon(op, d, n, m);
}

// SHL / SSHR / USHR Vd.2D, Vn.2D, #k (k in 1..63; SHL also 0).
void ShiftImm(compiler::Assembler* a, int kind, VRegister d, VRegister n,
              int k) {
  int32_t op;
  switch (kind) {
    case 0:  // SHL: immh:immb = 64 + k
      op = 0x4F005400 | ((64 + k) << 16);
      break;
    case 1:  // SSHR: immh:immb = 128 - k
      op = 0x4F000400 | ((128 - k) << 16);
      break;
    default:  // USHR
      op = 0x6F000400 | ((128 - k) << 16);
      break;
  }
  a->EmitRayaNeon(op, d, n);
}

}  // namespace

LocationSummary* RayaVecOpInstr::MakeLocationSummary(Zone* zone,
                                                     bool opt) const {
  const intptr_t inputs = InputCount();
  LocationSummary* locs =
      new (zone) LocationSummary(zone, inputs, 0, LocationSummary::kNoCall);
  for (intptr_t i = 0; i < inputs; i++) {
    const Representation rep = RequiredInputRepresentation(i);
    locs->set_in(i, rep == kUnboxedInt64 ? Location::RequiresRegister()
                                         : Location::RequiresFpuRegister());
  }
  if (representation() == kUnboxedInt64) {
    locs->set_out(0, Location::RequiresRegister());
  } else if (op() == kSelect || op() == kFFma || op() == kFNmadd ||
             op() == kFMsub || op() == kFNmsub) {
    // BIT: f (the false lanes); FMLA: the accumulator.
    locs->set_out(0, Location::SameAsFirstInput());
  } else {
    locs->set_out(0, Location::RequiresFpuRegister());
  }
  return locs;
}

void RayaVecOpInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  LocationSummary* locs = this->locs();
  compiler::Assembler* a = compiler->assembler();
  auto in = [&](intptr_t i) { return locs->in(i).fpu_reg(); };
  switch (op()) {
    case kScalarFma: {
      // FMADD Dd, Dn, Dm, Da: d = a + n * m.
      const VRegister d = locs->out(0).fpu_reg();
      a->EmitRayaNeon(0x1F400000 | (static_cast<int32_t>(in(2)) << 10), d,
                      in(0), in(1));
      return;
    }
    case kILane:
      __ vmovrd(locs->out(0).reg(), in(0), static_cast<int32_t>(imm()));
      return;
    case kISum: {
      const Register out = locs->out(0).reg();
      __ vmovrd(out, in(0), 0);
      __ vmovrd(TMP, in(0), 1);
      __ add(out, out, compiler::Operand(TMP));
      return;
    }
    default:
      break;
  }
  const VRegister d = locs->out(0).fpu_reg();
  switch (op()) {
    case kFAdd:
      __ vaddd(d, in(0), in(1));
      break;
    case kFSub:
      __ vsubd(d, in(0), in(1));
      break;
    case kFMul:
      __ vmuld(d, in(0), in(1));
      break;
    case kFDiv:
      __ vdivd(d, in(0), in(1));
      break;
    case kFMin:
      Neon(a, kFmin2d, d, in(0), in(1));
      break;
    case kFMax:
      Neon(a, kFmax2d, d, in(0), in(1));
      break;
    case kFNeg:
      __ vnegd(d, in(0));
      break;
    case kFAbs:
      __ vabsd(d, in(0));
      break;
    case kFSqrt:
      __ vsqrtd(d, in(0));
      break;
    case kFFloor:
      __ vfrintmd(d, in(0));
      break;
    case kFCeil:
      __ vfrintpd(d, in(0));
      break;
    case kFTrunc:
      __ vfrintzd(d, in(0));
      break;
    case kFRint:
      Neon(a, kFrintn2d, d, in(0));
      break;
    case kFFma:
    case kFNmadd:
    case kFMsub:
    case kFNmsub: {
      // Inputs (c, a, b), d is c: FMLA d, a, b (d += a * b; FMLS d -= a * b).
      ASSERT(d == in(0));
      const VRegister x = in(1), y = in(2);
      if (op() == kFMsub) __ vnegd(d, d);  // -c + a * b
      if (op() == kFNmadd) {
        Neon(a, kFmls2d, d, x, y);  // c - a * b
      } else {
        __ vfmlad(d, x, y);
      }
      if (op() == kFNmsub) __ vnegd(d, d);  // -(a * b + c)
      break;
    }
    case kFCmpEq:
      __ vfcmeqd(d, in(0), in(1));
      break;
    case kFCmpNe:
      __ vfcmeqd(d, in(0), in(1));
      Neon(a, kMvn, d, d);
      break;
    case kFCmpLt:
      __ vfcmgtd(d, in(1), in(0));
      break;
    case kFCmpLe:
      Neon(a, kFcmge2d, d, in(1), in(0));
      break;
    case kFToInt:
      Neon(a, kFcvtzs2d, d, in(0));
      break;
    case kIToFloat:
      Neon(a, kScvtf2d, d, in(0));
      break;
    case kIAdd:
      __ vaddx(d, in(0), in(1));
      break;
    case kISub:
      __ vsubx(d, in(0), in(1));
      break;
    case kIAnd:
      __ vand(d, in(0), in(1));
      break;
    case kIOr:
      __ vorr(d, in(0), in(1));
      break;
    case kIXor:
      __ veor(d, in(0), in(1));
      break;
    case kINot:
      Neon(a, kMvn, d, in(0));
      break;
    case kINeg:
      Neon(a, kNeg2d, d, in(0));
      break;
    case kIMul: {
      // No 2D MUL: both lanes through X16 / X17 (VTMP, then d).
      const VRegister x = in(0), y = in(1);
      for (int i = 0; i < 2; i++) {
        __ vmovrd(TMP, x, i);
        __ vmovrd(TMP2, y, i);
        __ mul(TMP, TMP, TMP2);
        __ vinsx(VTMP, i, TMP);
      }
      __ vmov(d, VTMP);
      break;
    }
    case kIShl:
      ShiftImm(a, 0, d, in(0), static_cast<int>(imm()));
      break;
    case kISar:
    case kIShr:
      if (imm() == 0) {
        __ vmov(d, in(0));
      } else {
        ShiftImm(a, op() == kISar ? 1 : 2, d, in(0), static_cast<int>(imm()));
      }
      break;
    case kICmpEq:
      Neon(a, kCmeq2d, d, in(0), in(1));
      break;
    case kICmpGt:
      Neon(a, kCmgt2d, d, in(0), in(1));
      break;
    case kSelect:
      // Inputs (f, t, mask): BIT d (= f), t, mask inserts t's bits where the
      // mask's are set.
      ASSERT(d == in(0));
      Neon(a, kBit, d, in(1), in(2));
      break;
    case kFSplat:
      __ vdupd(d, in(0), 0);
      break;
    case kISplat:
      __ vdupx(d, locs->in(0).reg());
      break;
    case kZero:
      __ veor(d, d, d);
      break;
    case kSplatConst:
      // LDR d from the pool (LoadDImmediate), DUP: two instructions.
      __ LoadDImmediate(d, bit_cast<double>(imm()));
      __ vdupd(d, d, 0);
      break;
    case kFMake: {
      const VRegister s0 = in(0), s1 = in(1);
      const VRegister t = (d == s1) ? VTMP : d;
      __ vinsd(t, 0, s0, 0);
      __ vinsd(t, 1, s1, 0);
      if (t != d) __ vmov(d, t);
      break;
    }
    case kIMake:
      __ vinsx(d, 0, locs->in(0).reg());
      __ vinsx(d, 1, locs->in(1).reg());
      break;
    case kFLane:
      __ vdupd(d, in(0), static_cast<int32_t>(imm()));
      break;
    case kFSum:
      Neon(a, kFaddpD, d, in(0));
      break;
    case kFMinLane:
      Neon(a, kFminpD, d, in(0));
      break;
    case kFMaxLane:
      Neon(a, kFmaxpD, d, in(0));
      break;
    default:
      UNREACHABLE();
  }
}

LocationSummary* RayaVecUnboxInstr::MakeLocationSummary(Zone* zone,
                                                        bool opt) const {
  LocationSummary* locs =
      new (zone) LocationSummary(zone, 1, 0, LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecUnboxInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  __ LoadQFromOffset(locs()->out(0).fpu_reg(), locs()->in(0).reg(),
                     static_cast<int32_t>(offset() - kHeapObjectTag));
}

LocationSummary* RayaVecBoxInstr::MakeLocationSummary(Zone* zone,
                                                      bool opt) const {
  const intptr_t n = InputCount();
  LocationSummary* locs = new (zone)
      LocationSummary(zone, n, 1, LocationSummary::kCallOnSlowPath);
  for (intptr_t i = 0; i < n; i++) {
    locs->set_in(i, Location::RequiresFpuRegister());
  }
  locs->set_temp(0, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresRegister());
  return locs;
}

void RayaVecBoxInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register out = locs()->out(0).reg();
  const Register temp = locs()->temp(0).reg();
  BoxAllocationSlowPath::Allocate(compiler, this, cls(), out, temp);
  // The words after the lanes (alignment padding) must be valid for the GC:
  // the inline allocation doesn't initialize them.
  for (intptr_t off = offset() + InputCount() * width();
       off < static_cast<intptr_t>(
                 compiler::target::Class::GetInstanceSize(cls()));
       off += compiler::target::kWordSize) {
    __ str(ZR, compiler::FieldAddress(out, off));
  }
  for (intptr_t i = 0; i < InputCount(); i++) {
    __ StoreQToOffset(
        locs()->in(i).fpu_reg(), out,
        static_cast<int32_t>(offset() + i * width() - kHeapObjectTag));
  }
}

LocationSummary* RayaVecLoadInstr::MakeLocationSummary(Zone* zone,
                                                       bool opt) const {
  LocationSummary* locs =
      new (zone) LocationSummary(zone, 2, 0, LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_out(0, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecLoadInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register array = locs()->in(0).reg();
  const Register index = locs()->in(1).reg();
  __ ldr(TMP, compiler::FieldAddress(
                  array, compiler::target::PointerBase::data_offset()));
  __ add(TMP, TMP, compiler::Operand(index, LSL, 3));
  __ LoadQFromOffset(locs()->out(0).fpu_reg(), TMP,
                     static_cast<int32_t>(8 * lane_offset()));
}

LocationSummary* RayaVecStoreInstr::MakeLocationSummary(Zone* zone,
                                                        bool opt) const {
  LocationSummary* locs =
      new (zone) LocationSummary(zone, 3, 0, LocationSummary::kNoCall);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_in(2, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecStoreInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register array = locs()->in(0).reg();
  const Register index = locs()->in(1).reg();
  __ ldr(TMP, compiler::FieldAddress(
                  array, compiler::target::PointerBase::data_offset()));
  __ add(TMP, TMP, compiler::Operand(index, LSL, 3));
  __ StoreQToOffset(locs()->in(2).fpu_reg(), TMP,
                    static_cast<int32_t>(8 * lane_offset()));
}

namespace {

// Throws the RangeError of a gather: the first lane not an index of the
// table, through the Thread slots (as RangeErrorSlowPath, unboxed).
class RayaGatherErrorSlowPath : public ThrowErrorSlowPathCode {
 public:
  RayaGatherErrorSlowPath(RayaVecGatherInstr* instr,
                          Register length,
                          Register index,
                          VRegister lanes,
                          Register offset)
      : ThrowErrorSlowPathCode(instr, kRangeErrorUnboxedInt64RuntimeEntry),
        length_(length),
        index_(index),
        lanes_(lanes),
        offset_(offset) {}
  virtual const char* name() { return "raya gather"; }
  virtual intptr_t GetNumberOfArgumentsForRuntimeCall() { return 0; }

  virtual void EmitCodeAtSlowPathEntry(FlowGraphCompiler* compiler) {
    compiler::Label found;
    for (int i = 0; i < 2; i++) {
      __ vmovrd(index_, lanes_, i);
      __ add(index_, index_, compiler::Operand(offset_));
      __ cmp(index_, compiler::Operand(length_));
      __ b(&found, CS);
    }
    __ Bind(&found);
  }

  virtual void PushArgumentsForRuntimeCall(FlowGraphCompiler* compiler) {
    __ StoreToOffset(length_, THR,
                     compiler::target::Thread::unboxed_runtime_arg_offset());
    __ StoreToOffset(
        index_, THR,
        compiler::target::Thread::unboxed_runtime_arg_offset() + kInt64Size);
  }

 private:
  const Register length_;
  const Register index_;
  const VRegister lanes_;
  const Register offset_;
};

}  // namespace

namespace {

class RayaCheckErrorSlowPath : public ThrowErrorSlowPathCode {
 public:
  RayaCheckErrorSlowPath(RayaVecCheckInstr* instr,
                         Register length,
                         Register index,
                         Register report)
      : ThrowErrorSlowPathCode(instr, kRangeErrorUnboxedInt64RuntimeEntry),
        length_(length),
        index_(index),
        report_(report),
        n_(instr->n()) {}
  virtual const char* name() { return "raya check"; }
  virtual intptr_t GetNumberOfArgumentsForRuntimeCall() { return 0; }
  virtual void EmitCodeAtSlowPathEntry(FlowGraphCompiler* compiler) {
    // index, or index + n - 1 when index itself is in range.
    __ AddImmediate(report_, index_, n_ - 1);
    __ cmp(index_, compiler::Operand(length_));
    __ csel(report_, index_, report_, CS);
  }
  virtual void PushArgumentsForRuntimeCall(FlowGraphCompiler* compiler) {
    __ StoreToOffset(length_, THR,
                     compiler::target::Thread::unboxed_runtime_arg_offset());
    __ StoreToOffset(
        report_, THR,
        compiler::target::Thread::unboxed_runtime_arg_offset() + kInt64Size);
  }

 private:
  const Register length_, index_, report_;
  const intptr_t n_;
};

}  // namespace

LocationSummary* RayaVecCheckInstr::MakeLocationSummary(Zone* zone,
                                                        bool opt) const {
  LocationSummary* locs = new (zone)
      LocationSummary(zone, 2, 2, LocationSummary::kCallOnSlowPath);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresRegister());
  locs->set_temp(0, Location::RequiresRegister());
  locs->set_temp(1, Location::RequiresRegister());
  locs->set_out(0, Location::SameAsFirstInput());
  return locs;
}

void RayaVecCheckInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register index = locs()->in(0).reg();
  const Register array = locs()->in(1).reg();
  const Register length = locs()->temp(0).reg();
  const Register t = locs()->temp(1).reg();
  auto* slow = new RayaCheckErrorSlowPath(this, length, index, t);
  compiler->AddSlowPathCode(slow);
  __ LoadCompressedSmi(
      length, compiler::FieldAddress(
                  array, compiler::target::TypedDataBase::length_offset()));
  __ SmiUntag(length);
  // index <u length (a negative index is huge), then length - index >= n.
  __ cmp(index, compiler::Operand(length));
  __ b(slow->entry_label(), CS);
  __ sub(t, length, compiler::Operand(index));
  __ CompareImmediate(t, n());
  __ b(slow->entry_label(), LT);
}

namespace {
// LDR Dt, [Xn, Xm, LSL #3].
void a_ld_d(compiler::Assembler* a, VRegister t, Register n, Register m) {
  a->EmitRayaNeonGeneral(0xFC607800 | (static_cast<int32_t>(m) << 16), t, n);
}
}  // namespace

LocationSummary* RayaVecGatherInstr::MakeLocationSummary(Zone* zone,
                                                         bool opt) const {
  LocationSummary* locs = new (zone)
      LocationSummary(zone, 3, 4, LocationSummary::kCallOnSlowPath);
  locs->set_in(0, Location::RequiresRegister());
  locs->set_in(1, Location::RequiresFpuRegister());
  locs->set_in(2, Location::RequiresRegister());
  locs->set_temp(0, Location::RequiresRegister());  // length
  locs->set_temp(1, Location::RequiresRegister());  // data
  locs->set_temp(2, Location::RequiresRegister());  // lane 0's index
  locs->set_temp(3, Location::RequiresRegister());  // lane 1's index
  locs->set_out(0, Location::RequiresFpuRegister());
  return locs;
}

void RayaVecGatherInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  const Register table = locs()->in(0).reg();
  const VRegister idx = locs()->in(1).fpu_reg();
  const Register offset = locs()->in(2).reg();
  const Register length = locs()->temp(0).reg();
  const Register data = locs()->temp(1).reg();
  const Register i0 = locs()->temp(2).reg(), i1 = locs()->temp(3).reg();
  const VRegister d = locs()->out(0).fpu_reg();
  // The slow path finds the bad lane in data's register (it throws).
  auto* slow = new RayaGatherErrorSlowPath(this, length, data, idx, offset);
  compiler->AddSlowPathCode(slow);
  __ LoadCompressedSmi(
      length, compiler::FieldAddress(
                  table, compiler::target::TypedDataBase::length_offset()));
  __ SmiUntag(length);
  // Both indices first (d may be idx), each checked, then LDR d (lane 0,
  // the other cleared) and LD1 {d.d}[1] (lane 1).
  __ vmovrd(i0, idx, 0);
  __ vmovrd(i1, idx, 1);
  __ add(i0, i0, compiler::Operand(offset));
  __ add(i1, i1, compiler::Operand(offset));
  __ cmp(i0, compiler::Operand(length));
  __ b(slow->entry_label(), CS);
  __ cmp(i1, compiler::Operand(length));
  __ b(slow->entry_label(), CS);
  __ ldr(data, compiler::FieldAddress(
                   table, compiler::target::PointerBase::data_offset()));
  __ add(i1, data, compiler::Operand(i1, LSL, 3));
  // LDR Dd, [data, i0, LSL #3].
  a_ld_d(compiler->assembler(), d, data, i0);
  // LD1 {Vd.D}[1], [i1].
  compiler->assembler()->EmitRayaNeonGeneral(
      0x4D408400, d, i1);
}

}  // namespace dart

#endif  // defined(TARGET_ARCH_ARM64)
