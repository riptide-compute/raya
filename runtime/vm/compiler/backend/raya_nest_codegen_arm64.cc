// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-036): RayaNestInstr on arm64. See raya_nest_codegen.h.
//
// Byte dot product: NEON UDOT/SDOT, 128 bytes and 8 accumulators per step,
// the 32-bit lanes folded into 64-bit sums (UADALP/SADALP) every 16384
// steps; 16-byte steps, then a byte loop, for the tail. On 256-bit SVE
// (Graviton3) a dot product of kSveDotMin to kSveDotMax bytes runs as SVE
// UDOT/SDOT, 128 bytes per step, with a predicated last step.
//
// Polynomial product c[i + j] += x[i] * y[j]: the shorter list gives the
// taps, the other the data. For each pass of up to 256 taps t (reversed,
// zero-padded to a multiple of 16, in a stack buffer R), every output p of
// the pass is a correlation sum_t R[t] * D[p + t] of the data D padded with
// k - 1 zeros in front. The data is staged 256 outputs at a time into a
// zero-filled stack buffer F (so no load reads outside y). Blocks of 16
// outputs keep 4 accumulators of 4 x 32 bits; for each 4 taps, UDOT by
// element multiplies 4 sliding 4-byte windows of D (built by TBL from one
// 16-byte load, kept in 4 registers that rotate as the taps advance) by the
// 4 taps. A block skips the taps that only meet the zero padding. The 32-bit
// sums are then added to c (SADDW/SADDW2 for a 64-bit c).
//
// The stack buffer sits below the native stack pointer (CSP), which in Dart
// code is well below the Dart stack (SP, R15), so nothing else uses it.

#include "vm/globals.h"  // Needed here to get TARGET_ARCH_ARM64.
#if defined(TARGET_ARCH_ARM64)

#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/locations.h"
#include "vm/compiler/backend/raya_nest_codegen.h"

#define __ compiler->assembler()->

namespace dart {


namespace {

constexpr intptr_t kScratch = 1024;  // stack buffer bytes (multiple of 16)
// R (the taps, 256 bytes) is at the buffer start.
constexpr intptr_t kTempAt = 256;    // a partial block's sums: 128 bytes
constexpr intptr_t kStageAt = 384;   // F: up to 256 + 256 + 32 bytes

// Raw A64 encodings the assembler has no helper for. Vector registers are
// plain numbers 0-31.
class A64 {
 public:
  explicit A64(compiler::Assembler* assembler) : a_(assembler) {}

  void Raw(uint32_t w) { a_->Emit(static_cast<int32_t>(w)); }
  static uint32_t X(Register r) { return static_cast<uint32_t>(r); }

  // LDR/STR Qt, [Xn, #imm] (imm: a multiple of 16, < 65536).
  void LdrQ(int t, Register n, intptr_t imm) {
    ASSERT(imm >= 0 && imm < 65536 && (imm & 15) == 0);
    Raw(0x3DC00000 | (imm / 16) << 10 | X(n) << 5 | t);
  }
  void StrQ(int t, Register n, intptr_t imm) {
    ASSERT(imm >= 0 && imm < 65536 && (imm & 15) == 0);
    Raw(0x3D800000 | (imm / 16) << 10 | X(n) << 5 | t);
  }
  // LDUR Qt, [Xn, #simm9].
  void LdurQ(int t, Register n, intptr_t imm) {
    ASSERT(imm >= -256 && imm < 256);
    Raw(0x3CC00000 | (static_cast<uint32_t>(imm) & 0x1FF) << 12 | X(n) << 5 |
        t);
  }
  // LDR/STR Qt, [Xn], #imm (post-index).
  void LdrQPost(int t, Register n, intptr_t imm) {
    Raw(0x3CC00400 | (static_cast<uint32_t>(imm) & 0x1FF) << 12 | X(n) << 5 |
        t);
  }
  void StrQPost(int t, Register n, intptr_t imm) {
    Raw(0x3C800400 | (static_cast<uint32_t>(imm) & 0x1FF) << 12 | X(n) << 5 |
        t);
  }
  // LDP/STP Qt1, Qt2, [Xn, #imm] and LDP post-index (imm: multiple of 16).
  void LdpQ(int t1, int t2, Register n, intptr_t imm) {
    ASSERT((imm & 15) == 0 && imm >= -1024 && imm < 1024);
    Raw(0xAD400000 | (static_cast<uint32_t>(imm / 16) & 0x7F) << 15 | t2 << 10 |
        X(n) << 5 | t1);
  }
  void StpQ(int t1, int t2, Register n, intptr_t imm) {
    ASSERT((imm & 15) == 0 && imm >= -1024 && imm < 1024);
    Raw(0xAD000000 | (static_cast<uint32_t>(imm / 16) & 0x7F) << 15 | t2 << 10 |
        X(n) << 5 | t1);
  }
  void LdpQPost(int t1, int t2, Register n, intptr_t imm) {
    ASSERT((imm & 15) == 0 && imm >= -1024 && imm < 1024);
    Raw(0xACC00000 | (static_cast<uint32_t>(imm / 16) & 0x7F) << 15 | t2 << 10 |
        X(n) << 5 | t1);
  }
  // UDOT/SDOT Vd.4S, Vn.16B, Vm.16B.
  void Dot(bool sgn, int d, int n, int m) {
    Raw((sgn ? 0x4E809400u : 0x6E809400u) | m << 16 | n << 5 | d);
  }
  // UDOT/SDOT Vd.4S, Vn.16B, Vm.4B[idx].
  void DotElem(bool sgn, int d, int n, int m, int idx) {
    ASSERT(0 <= idx && idx < 4);
    Raw((sgn ? 0x4F80E000u : 0x6F80E000u) | (idx & 1) << 21 | (m & 16) << 16 |
        (m & 15) << 16 | (idx >> 1) << 11 | n << 5 | d);
  }
  // TBL Vd.16B, {Vn.16B}, Vm.16B.
  void Tbl(int d, int n, int m) { Raw(0x4E000000 | m << 16 | n << 5 | d); }
  // MOVI Vd.2D, #0.
  void Zero(int d) { Raw(0x6F00E400 | d); }
  void Add4S(int d, int n, int m) { Raw(0x4EA08400 | m << 16 | n << 5 | d); }
  void Add2D(int d, int n, int m) { Raw(0x4EE08400 | m << 16 | n << 5 | d); }
  // UADALP/SADALP Vd.2D, Vn.4S.
  void Adalp(bool sgn, int d, int n) {
    Raw((sgn ? 0x4EA06800u : 0x6EA06800u) | n << 5 | d);
  }
  // SADDW Vd.2D, Vn.2D, Vm.2S (hi: SADDW2, Vm.4S's upper half).
  void Saddw(int d, int n, int m, bool hi) {
    Raw((hi ? 0x4EA01000u : 0x0EA01000u) | m << 16 | n << 5 | d);
  }
  // ADDP Dd, Vn.2D.
  void AddpD(int d, int n) { Raw(0x5EF1B800 | n << 5 | d); }
  // FMOV Xd, Dn / FMOV Dd, Xn / INS Vd.D[1], Xn.
  void FmovXD(Register d, int n) { Raw(0x9E660000 | n << 5 | X(d)); }
  void FmovDX(int d, Register n) { Raw(0x9E670000 | X(n) << 5 | d); }
  void InsD1(int d, Register n) { Raw(0x4E181C00 | X(n) << 5 | d); }
  // REV64 Vd.16B, Vn.16B and EXT Vd.16B, Vn.16B, Vm.16B, #imm.
  void Rev64(int d, int n) { Raw(0x4E200800 | n << 5 | d); }
  void Ext(int d, int n, int m, int imm) {
    Raw(0x6E000000 | m << 16 | imm << 11 | n << 5 | d);
  }
  // SUB SP, SP, #imm / ADD SP, SP, #imm / ADD Xd, SP, #0 (imm < 4096).
  void SubSp(intptr_t imm) {
    ASSERT(imm > 0 && imm < 4096);
    Raw(0xD10003FF | imm << 10);
  }
  void AddSp(intptr_t imm) {
    ASSERT(imm > 0 && imm < 4096);
    Raw(0x910003FF | imm << 10);
  }
  void MovFromSp(Register d) { Raw(0x910003E0 | X(d)); }

  // SVE (256-bit vectors on the CPUs that set kArmSve256).
  // PTRUE Pd.B (all).
  void SvePtrueB(int pd) { Raw(0x2518E3E0 | pd); }
  // WHILELO Pd.B, Xn, Xm.
  void SveWhileloB(int pd, Register n, Register m) {
    Raw(0x25201C00 | X(m) << 16 | X(n) << 5 | pd);
  }
  // LD1B {Zt.B}, Pg/Z, [Xn, Xm].
  void SveLd1b(int t, int pg, Register n, Register m) {
    Raw(0xA4004000 | X(m) << 16 | pg << 10 | X(n) << 5 | t);
  }
  // UDOT/SDOT Zda.S, Zn.B, Zm.B.
  void SveDot(bool sgn, int da, int n, int m) {
    Raw((sgn ? 0x44800000u : 0x44800400u) | m << 16 | n << 5 | da);
  }
  // UADDV/SADDV Dd, Pg, Zn.S.
  void SveAddv(bool sgn, int d, int pg, int n) {
    Raw((sgn ? 0x04802000u : 0x04812000u) | pg << 10 | n << 5 | d);
  }
  // DUP Zd.S, #0.
  void SveZero(int d) { Raw(0x25B8C000 | d); }
  // INCB Xdn (by the vector length in bytes).
  void SveIncb(Register dn) { Raw(0x0430E3E0 | X(dn)); }

 private:
  compiler::Assembler* a_;
};

// Checks that `obj` is a typed-data list whose class id is in
// [cid, cid + count) and not an unmodifiable view if `writable`; loads its
// data address and length (elements). Jumps to `fail` otherwise.
void CheckList(FlowGraphCompiler* compiler,
               Register obj,
               intptr_t cid,
               intptr_t count,
               bool writable,
               Register ptr,
               Register len,
               Register tmp,
               compiler::Label* fail) {
  __ LoadClassId(tmp, obj);
  __ AddImmediate(tmp, tmp, -cid);
  __ CompareImmediate(tmp, count);
  __ b(fail, CS);
  if (writable) {
    __ AndImmediate(tmp, tmp, kNumTypedDataCidRemainders - 1);
    __ CompareImmediate(tmp, kTypedDataCidRemainderUnmodifiable);
    __ b(fail, EQ);
  }
  __ LoadFieldFromOffset(ptr, obj, compiler::target::PointerBase::data_offset());
  __ LoadCompressedSmiFieldFromOffset(
      len, obj, compiler::target::TypedDataBase::length_offset());
  __ SmiUntag(len);
}

// `off` >= 0 and `off` + `count` <= `len` (count >= 1, len >= 0).
void CheckRange(FlowGraphCompiler* compiler,
                Register off,
                Register count,
                Register len,
                Register tmp,
                compiler::Label* fail) {
  __ tbnz(fail, off, 63);
  __ sub(tmp, len, compiler::Operand(count));
  __ cmp(off, compiler::Operand(tmp));
  __ b(fail, GT);
}

void EmitDot(FlowGraphCompiler* compiler, RayaNestInstr* instr) {
  A64 v(compiler->assembler());
  const bool sgn = (instr->code() & RayaNestInstr::kSignedBytes) != 0;
  const intptr_t cid = sgn ? kTypedDataInt8ArrayCid : kTypedDataUint8ArrayCid;
  // Uint8List and Uint8ClampedList read alike.
  const intptr_t cids = sgn ? kNumTypedDataCidRemainders
                            : 2 * kNumTypedDataCidRemainders;
  // In: R0 a, R1 b, R2 n, R3 aOff, R4 bOff, R5 cpu. Out: R0.
  compiler::Label fail, done, sve, neon, big, block, tail16, scalar, scalar_loop, finish;
  __ tbz(&fail, R5, RayaNestCodegen::kArmDot);
  CheckList(compiler, R0, cid, cids, false, R10, R11, R12, &fail);
  CheckList(compiler, R1, cid, cids, false, R12, R13, R14, &fail);
  __ CompareImmediate(R2, 0);
  __ b(&fail, LE);
  CheckRange(compiler, R3, R2, R11, R14, &fail);
  CheckRange(compiler, R4, R2, R13, R14, &fail);
  __ add(R10, R10, compiler::Operand(R3));  // a
  __ add(R12, R12, compiler::Operand(R4));  // b
  __ mov(R6, R2);                 // bytes left

  // SVE for the long ones on 256-bit SVE.
  __ tbz(&neon, R5, RayaNestCodegen::kArmSve256);
  __ CompareImmediate(R6, RayaNestCodegen::kSveDotMin);
  __ b(&neon, LT);
  __ CompareImmediate(R6, RayaNestCodegen::kSveDotMax);
  __ b(&sve, LT);

  __ Bind(&neon);
  for (int i = 0; i < 10; i++) v.Zero(i);  // v0-v7 32-bit, v8-v9 64-bit
  __ Bind(&big);
  __ CompareImmediate(R6, 128);
  __ b(&tail16, LT);
  // This block: min(left / 128, 16384) steps (each lane stays exact).
  __ LsrImmediate(R7, R6, 7);
  __ LoadImmediate(R8, 16384);
  __ cmp(R7, compiler::Operand(R8));
  __ csel(R7, R7, R8, LS);
  __ sub(R6, R6, compiler::Operand(R7, LSL, 7));
  __ Bind(&block);
  for (int i = 0; i < 4; i++) v.LdpQPost(16 + 2 * i, 17 + 2 * i, R10, 32);
  for (int i = 0; i < 4; i++) v.LdpQPost(24 + 2 * i, 25 + 2 * i, R12, 32);
  for (int i = 0; i < 8; i++) v.Dot(sgn, i, 16 + i, 24 + i);
  __ subs(R7, R7, compiler::Operand(1));
  __ b(&block, NE);
  for (int i = 0; i < 8; i++) v.Adalp(sgn, 8 + (i & 1), i);
  for (int i = 0; i < 8; i++) v.Zero(i);
  __ b(&big);
  __ Bind(&tail16);  // at most 7 steps of 16
  __ CompareImmediate(R6, 16);
  __ b(&scalar, LT);
  v.LdrQPost(16, R10, 16);
  v.LdrQPost(20, R12, 16);
  v.Dot(sgn, 0, 16, 20);
  __ sub(R6, R6, compiler::Operand(16));
  __ b(&tail16);
  __ Bind(&scalar);
  v.Adalp(sgn, 8, 0);
  v.Add2D(8, 8, 9);
  v.AddpD(8, 8);
  v.FmovXD(R9, 8);
  __ cbz(&finish, R6);
  __ Bind(&scalar_loop);
  const compiler::OperandSize byte =
      sgn ? compiler::kByte : compiler::kUnsignedByte;
  __ ldr(R14, compiler::Address(R10, 1, compiler::Address::PostIndex), byte);
  __ ldr(R13, compiler::Address(R12, 1, compiler::Address::PostIndex), byte);
  __ madd(R9, R14, R13, R9);
  __ subs(R6, R6, compiler::Operand(1));
  __ b(&scalar_loop, NE);
  __ Bind(&finish);
  __ mov(R0, R9);
  __ b(&done);

  // SVE: R7 index, R6 n; z0-z3 32-bit sums, 128 bytes per step at 256-bit
  // vectors (four vectors of each list), folded every 16384 steps into R9.
  __ Bind(&sve);
  {
    compiler::Label outer, inner, last, fold;
    const Register pa[4] = {R10, R11, R13, R14};
    const Register pb[4] = {R12, R1, R2, R3};
    for (int i = 1; i < 4; i++) {
      __ add(pa[i], R10, compiler::Operand(32 * i));
      __ add(pb[i], R12, compiler::Operand(32 * i));
    }
    __ LoadImmediate(R9, 0);
    __ LoadImmediate(R7, 0);
    v.SvePtrueB(0);
    __ Bind(&outer);
    for (int i = 0; i < 4; i++) v.SveZero(i);
    // R8: full steps this block.
    __ sub(R8, R6, compiler::Operand(R7));
    __ LsrImmediate(R8, R8, 7);
    __ LoadImmediate(R4, 16384);
    __ cmp(R8, compiler::Operand(R4));
    __ csel(R8, R8, R4, LS);
    __ cbz(&last, R8);
    __ Bind(&inner);
    for (int i = 0; i < 4; i++) {
      v.SveLd1b(16 + i, 0, pa[i], R7);
      v.SveLd1b(20 + i, 0, pb[i], R7);
    }
    for (int i = 0; i < 4; i++) v.SveDot(sgn, i, 16 + i, 20 + i);
    __ add(R7, R7, compiler::Operand(128));
    __ subs(R8, R8, compiler::Operand(1));
    __ b(&inner, NE);
    __ b(&fold);
    // Fewer than 128 bytes left: predicated steps (WHILELO), no tail loop.
    __ Bind(&last);
    {
      compiler::Label more;
      __ Bind(&more);
      v.SveWhileloB(1, R7, R6);
      __ b(&fold, PL);  // no active lane (N flag clear: first not active)
      v.SveLd1b(16, 1, R10, R7);
      v.SveLd1b(20, 1, R12, R7);
      v.SveDot(sgn, 0, 16, 20);
      v.SveIncb(R7);
      __ b(&more);
    }
    __ Bind(&fold);
    // Each 32-bit lane is exact; [SU]ADDV sums them in 64 bits.
    for (int z = 0; z < 4; z++) {
      v.SveAddv(sgn, 24, 0, z);
      v.FmovXD(R4, 24);
      __ add(R9, R9, compiler::Operand(R4));
    }
    __ cmp(R7, compiler::Operand(R6));
    __ b(&outer, LT);
    __ mov(R0, R9);
    __ b(&done);
  }

  __ Bind(&fail);
  __ LoadImmediate(R0, kMinInt64);
  __ Bind(&done);
}

void EmitPoly(FlowGraphCompiler* compiler, RayaNestInstr* instr) {
  A64 v(compiler->assembler());
  const bool sgn = (instr->code() & RayaNestInstr::kSignedBytes) != 0;
  const bool wide = (instr->code() & RayaNestInstr::kWideDst) != 0;
  const intptr_t cid = sgn ? kTypedDataInt8ArrayCid : kTypedDataUint8ArrayCid;
  const intptr_t cids = sgn ? kNumTypedDataCidRemainders
                            : 2 * kNumTypedDataCidRemainders;
  const intptr_t dcid = wide ? kTypedDataInt64ArrayCid : kTypedDataInt32ArrayCid;
  const int shift = wide ? 3 : 2;
  const intptr_t kTaps = RayaNestCodegen::kPolyTaps;
  const intptr_t kSeg = RayaNestCodegen::kPolySegment;
  // In: R0 dst, R1 x, R2 y, R3 n, R4 m, R5 dOff, R6 xOff, R7 yOff, R8 cpu.
  compiler::Label fail, done, ok_x, ok_y, no_swap;
  __ tbz(&fail, R8, RayaNestCodegen::kArmDot);
  CheckList(compiler, R1, cid, cids, false, R9, R10, R14, &fail);
  CheckList(compiler, R2, cid, cids, false, R11, R12, R14, &fail);
  CheckList(compiler, R0, dcid, 2 * kNumTypedDataCidRemainders, true, R13, R14,
            R19, &fail);
  __ CompareImmediate(R3, 0);
  __ b(&fail, LE);
  __ CompareImmediate(R4, 0);
  __ b(&fail, LE);
  CheckRange(compiler, R6, R3, R10, R19, &fail);
  CheckRange(compiler, R7, R4, R12, R19, &fail);
  __ add(R20, R3, compiler::Operand(R4));
  __ sub(R20, R20, compiler::Operand(1));  // outputs: n + m - 1
  CheckRange(compiler, R5, R20, R14, R19, &fail);
  __ add(R9, R9, compiler::Operand(R6));                // x
  __ add(R11, R11, compiler::Operand(R7));              // y
  __ add(R13, R13, compiler::Operand(R5, LSL, shift));  // c (output 0)
  // c's bytes must overlap neither source.
  __ add(R19, R13, compiler::Operand(R20, LSL, shift));  // c's end
  __ add(R23, R9, compiler::Operand(R3));
  __ cmp(R13, compiler::Operand(R23));
  __ b(&ok_x, CS);
  __ cmp(R9, compiler::Operand(R19));
  __ b(&fail, CC);
  __ Bind(&ok_x);
  __ add(R23, R11, compiler::Operand(R4));
  __ cmp(R13, compiler::Operand(R23));
  __ b(&ok_y, CS);
  __ cmp(R11, compiler::Operand(R19));
  __ b(&fail, CC);
  __ Bind(&ok_y);
  // Taps: the shorter (a product of bytes of one signedness commutes).
  __ cmp(R3, compiler::Operand(R4));
  __ b(&no_swap, LE);
  __ mov(R23, R9);
  __ mov(R9, R11);
  __ mov(R11, R23);
  __ mov(R23, R3);
  __ mov(R3, R4);
  __ mov(R4, R23);
  __ Bind(&no_swap);

  // A = R9 taps (N = R3), B = R11 data (M = R4), D = R13.
  const Register A = R9, N = R3, B = R11, M = R4, D = R13;
  const Register S = R12;   // stack buffer
  const Register I0 = R5;   // first tap of this pass
  const Register K = R6;    // taps in this pass
  const Register K16 = R7;  // K rounded up to 16
  const Register LC = R8;   // outputs of this pass: K + M - 1
  const Register SEG = R10;  // first output of this segment
  const Register P0 = R14;   // first output of this block
  const Register CNT = R19;
  const Register T0 = R0, T1 = R1, T2 = R2, T3 = R20, T4 = R23, T5 = R24,
                 T6 = R25;
  // Vector registers: v0-v3 sums; v16-v19 the windows; v20 a load; v24 taps;
  // v25 the window table; v30 zero.
  v.SubSp(kScratch);
  v.MovFromSp(S);
  // v25 = {0,1,2,3, 1,2,3,4, 2,3,4,5, 3,4,5,6}: lane k of a window is bytes
  // k..k+3 of the load.
  __ LoadImmediate(T0, 0x0403020103020100);
  v.FmovDX(25, T0);
  __ LoadImmediate(T0, 0x0605040305040302);
  v.InsD1(25, T0);
  v.Zero(30);
  __ LoadImmediate(I0, 0);

  compiler::Label pass, rev16, rev1, rev_done, seg, zero_f, copy16, copy1, copy_done,
      block, blk_lo_ok, blk_hi_ok, taps, block_next, partial, partial_loop,
      store_done, seg_next, pass_next, all_done;
  __ Bind(&pass);
  // K = min(kTaps, N - I0); K16 = (K + 15) & ~15; LC = K + M - 1.
  __ sub(K, N, compiler::Operand(I0));
  __ LoadImmediate(T0, kTaps);
  __ cmp(K, compiler::Operand(T0));
  __ csel(K, K, T0, LE);
  __ AddImmediate(K16, K, 15);
  __ AndImmediate(K16, K16, ~static_cast<int64_t>(15));
  __ add(LC, K, compiler::Operand(M));
  __ sub(LC, LC, compiler::Operand(1));
  // R[t] = A[I0 + K - 1 - t] for t < K, 0 up to K16.
  __ mov(T0, S);
  __ mov(T1, K16);
  {
    compiler::Label z;
    __ Bind(&z);
    v.StrQPost(30, T0, 16);
    __ subs(T1, T1, compiler::Operand(16));
    __ b(&z, NE);
  }
  __ add(T0, A, compiler::Operand(I0));
  __ add(T0, T0, compiler::Operand(K));  // the taps' end
  __ mov(T1, S);
  __ mov(T2, K);
  __ Bind(&rev16);
  __ CompareImmediate(T2, 16);
  __ b(&rev1, LT);
  __ sub(T0, T0, compiler::Operand(16));
  v.LdrQ(20, T0, 0);
  v.Rev64(20, 20);
  v.Ext(20, 20, 20, 8);
  v.StrQPost(20, T1, 16);
  __ sub(T2, T2, compiler::Operand(16));
  __ b(&rev16);
  __ Bind(&rev1);
  __ cbz(&rev_done, T2);
  __ sub(T0, T0, compiler::Operand(1));
  __ ldr(T3, compiler::Address(T0, 0), compiler::kUnsignedByte);
  __ str(T3, compiler::Address(T1, 1, compiler::Address::PostIndex), compiler::kUnsignedByte);
  __ sub(T2, T2, compiler::Operand(1));
  __ b(&rev1);
  __ Bind(&rev_done);

  __ LoadImmediate(SEG, 0);
  __ Bind(&seg);
  // F[e] = D[SEG + e] for e < F's length, where D[s] = B[s - (K - 1)]
  // inside B and 0 outside.
  // F's length: this segment's outputs (at most kSeg, rounded up to 16) +
  // K16 + 32, so small nests zero and copy little.
  __ sub(T6, LC, compiler::Operand(SEG));
  __ LoadImmediate(T1, kSeg);
  __ cmp(T6, compiler::Operand(T1));
  __ csel(T6, T6, T1, LT);
  __ AddImmediate(T6, T6, 15);
  __ AndImmediate(T6, T6, ~static_cast<int64_t>(15));
  __ add(T6, T6, compiler::Operand(K16));
  __ AddImmediate(T6, T6, 32);
  __ AddImmediate(T0, S, kStageAt);
  __ mov(T1, T6);
  __ Bind(&zero_f);  // (may zero 16 bytes more: F has room)
  v.StpQ(30, 30, T0, 0);
  __ add(T0, T0, compiler::Operand(32));
  __ subs(T1, T1, compiler::Operand(32));
  __ b(&zero_f, GT);
  // q range [qlo, qlo + len) of B; its part inside [0, M).
  __ sub(T2, SEG, compiler::Operand(K));
  __ add(T2, T2, compiler::Operand(1));            // qlo
  __ add(T3, T6, compiler::Operand(T2));  // qhi
  __ cmp(T2, compiler::Operand(0));
  __ csel(T4, T2, ZR, GT);               // vlo = max(qlo, 0)
  __ cmp(T3, compiler::Operand(M));
  __ csel(T5, T3, M, LT);                // vhi = min(qhi, M)
  __ subs(T6, T5, compiler::Operand(T4));          // bytes to copy
  __ b(&copy_done, LE);
  __ add(T0, B, compiler::Operand(T4));            // from B + vlo
  __ sub(T1, T4, compiler::Operand(T2));
  __ AddImmediate(T1, T1, kStageAt);
  __ add(T1, T1, compiler::Operand(S));            // to F + (vlo - qlo)
  __ Bind(&copy16);
  __ CompareImmediate(T6, 16);
  __ b(&copy1, LT);
  v.LdrQPost(20, T0, 16);
  v.StrQPost(20, T1, 16);
  __ sub(T6, T6, compiler::Operand(16));
  __ b(&copy16);
  __ Bind(&copy1);
  __ cbz(&copy_done, T6);
  __ ldr(T3, compiler::Address(T0, 1, compiler::Address::PostIndex), compiler::kUnsignedByte);
  __ str(T3, compiler::Address(T1, 1, compiler::Address::PostIndex), compiler::kUnsignedByte);
  __ sub(T6, T6, compiler::Operand(1));
  __ b(&copy1);
  __ Bind(&copy_done);

  __ mov(P0, SEG);
  __ Bind(&block);
  // Tap vectors c (16 taps each) in [clo, chi): a vector whose windows read
  // only padding adds nothing. chi = min(K16 / 16, (K + M - 2 - P0) / 16 + 1),
  // clo = max(0, ceil((K - 31 - P0) / 16)).
  __ add(T2, K, compiler::Operand(M));
  __ sub(T2, T2, compiler::Operand(2));
  __ sub(T2, T2, compiler::Operand(P0));
  __ LsrImmediate(T2, T2, 4);
  __ add(T2, T2, compiler::Operand(1));
  __ LsrImmediate(T3, K16, 4);
  __ cmp(T2, compiler::Operand(T3));
  __ csel(T2, T2, T3, LT);  // chi
  __ sub(T3, K, compiler::Operand(P0));
  __ subs(T3, T3, compiler::Operand(31 - 15));  // K - 31 - P0 + 15
  __ csel(T3, T3, ZR, GT);
  __ LsrImmediate(T3, T3, 4);  // clo
  __ subs(CNT, T2, compiler::Operand(T3));
  __ b(&block_next, LE);
  for (int i = 0; i < 4; i++) v.Zero(i);
  // T1: window base F + (P0 - SEG) + 16 clo; T2: taps R + 16 clo.
  __ sub(T1, P0, compiler::Operand(SEG));
  __ add(T1, T1, compiler::Operand(T3, LSL, 4));
  __ AddImmediate(T1, T1, kStageAt);
  __ add(T1, T1, compiler::Operand(S));
  __ add(T2, S, compiler::Operand(T3, LSL, 4));
  for (int w = 0; w < 4; w++) {
    v.LdurQ(20, T1, 4 * w);
    v.Tbl(16 + w, 20, 25);
  }
  __ Bind(&taps);
  v.LdrQPost(24, T2, 16);
  for (int u = 0; u < 4; u++) {
    for (int k = 0; k < 4; k++) {
      v.DotElem(sgn, k, 16 + (u + k) % 4, 24, u);
    }
    v.LdurQ(20, T1, 16 + 4 * u);
    v.Tbl(16 + u, 20, 25);
  }
  __ add(T1, T1, compiler::Operand(16));
  __ subs(CNT, CNT, compiler::Operand(1));
  __ b(&taps, NE);
  // Add the 16 sums to c[I0 + P0 ...].
  __ add(T0, I0, compiler::Operand(P0));
  __ add(T0, D, compiler::Operand(T0, LSL, shift));
  __ sub(T3, LC, compiler::Operand(P0));
  __ CompareImmediate(T3, 16);
  __ b(&partial, LT);
  if (wide) {
    for (int h = 0; h < 2; h++) {
      v.LdpQ(16, 17, T0, 64 * h);
      v.LdpQ(18, 19, T0, 64 * h + 32);
      v.Saddw(16, 16, 2 * h, false);
      v.Saddw(17, 17, 2 * h, true);
      v.Saddw(18, 18, 2 * h + 1, false);
      v.Saddw(19, 19, 2 * h + 1, true);
      v.StpQ(16, 17, T0, 64 * h);
      v.StpQ(18, 19, T0, 64 * h + 32);
    }
  } else {
    v.LdpQ(16, 17, T0, 0);
    v.LdpQ(18, 19, T0, 32);
    for (int i = 0; i < 4; i++) v.Add4S(16 + i, 16 + i, i);
    v.StpQ(16, 17, T0, 0);
    v.StpQ(18, 19, T0, 32);
  }
  __ b(&store_done);
  __ Bind(&partial);  // the last block of the pass: T3 < 16 outputs
  __ AddImmediate(T1, S, kTempAt);
  v.StpQ(0, 1, T1, 0);
  v.StpQ(2, 3, T1, 32);
  {
    // 4 outputs at a time while 4 are left, then one at a time.
    compiler::Label four, ones;
    __ Bind(&four);
    __ CompareImmediate(T3, 4);
    __ b(&ones, LT);
    v.LdrQPost(20, T1, 16);
    if (wide) {
      v.LdpQ(21, 22, T0, 0);
      v.Saddw(21, 21, 20, false);
      v.Saddw(22, 22, 20, true);
      v.StpQ(21, 22, T0, 0);
      __ add(T0, T0, compiler::Operand(32));
    } else {
      v.LdrQ(21, T0, 0);
      v.Add4S(21, 21, 20);
      v.StrQPost(21, T0, 16);
    }
    __ sub(T3, T3, compiler::Operand(4));
    __ b(&four);
    __ Bind(&ones);
    __ cbz(&store_done, T3);
  }
  __ Bind(&partial_loop);
  __ ldr(T4, compiler::Address(T1, 4, compiler::Address::PostIndex), compiler::kFourBytes);
  if (wide) {
    __ ldr(T5, compiler::Address(T0, 0));
    __ add(T5, T5, compiler::Operand(T4));
    __ str(T5, compiler::Address(T0, 8, compiler::Address::PostIndex));
  } else {
    __ ldr(T5, compiler::Address(T0, 0), compiler::kUnsignedFourBytes);
    __ add(T5, T5, compiler::Operand(T4));
    __ str(T5, compiler::Address(T0, 4, compiler::Address::PostIndex), compiler::kUnsignedFourBytes);
  }
  __ subs(T3, T3, compiler::Operand(1));
  __ b(&partial_loop, NE);
  __ Bind(&store_done);
  __ Bind(&block_next);
  __ add(P0, P0, compiler::Operand(16));
  __ cmp(P0, compiler::Operand(LC));
  __ b(&seg_next, GE);
  __ sub(T0, P0, compiler::Operand(SEG));
  __ CompareImmediate(T0, kSeg);
  __ b(&block, LT);
  __ Bind(&seg_next);
  __ AddImmediate(SEG, SEG, kSeg);
  __ cmp(SEG, compiler::Operand(LC));
  __ b(&seg, LT);
  __ Bind(&pass_next);
  __ AddImmediate(I0, I0, kTaps);
  __ cmp(I0, compiler::Operand(N));
  __ b(&pass, LT);
  __ Bind(&all_done);
  v.AddSp(kScratch);
  __ LoadImmediate(R0, 1);
  __ b(&done);

  __ Bind(&fail);
  __ LoadImmediate(R0, 0);
  __ Bind(&done);
}

}  // namespace

LocationSummary* RayaNestInstr::MakeLocationSummary(Zone* zone,
                                                    bool opt) const {
  const intptr_t inputs = InputCount();
  LocationSummary* locs = new (zone)
      LocationSummary(zone, inputs, /*temp_count=*/0, LocationSummary::kCall);
  for (intptr_t i = 0; i < inputs; i++) {
    locs->set_in(i, Location::RegisterLocation(static_cast<Register>(i)));
  }
  locs->set_out(0, Location::RegisterLocation(R0));
  return locs;
}

void RayaNestInstr::EmitNativeCode(FlowGraphCompiler* compiler) {
  if (kind() == kDot) {
    EmitDot(compiler, this);
  } else {
    EmitPoly(compiler, this);
  }
}

}  // namespace dart

#endif  // defined(TARGET_ARCH_ARM64)
