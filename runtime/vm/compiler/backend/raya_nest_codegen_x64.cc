// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-036): RayaNestInstr on x64. See raya_nest_codegen.h.
//
// VPDPBUSD multiplies unsigned bytes by signed bytes. For unsigned x
// unsigned one side is moved to signed (b - 128, an XOR with 0x80) and 128
// times the other side's sum is added back; for signed x signed one side is
// moved to unsigned (a + 128) and 128 times the other side's sum taken off.
//
// Byte dot product (AVX-512 VNNI): 256 bytes and 4 accumulators per step;
// the side sum is VPSADBW (another port) into 64-bit lanes; 32-bit lanes are
// widened into 64-bit sums every 16384 steps; the tail uses masked loads
// (masked-off bytes are 0 and add nothing). AVX2: bytes widened to 16 bits
// (VPMOVZXBW / VPMOVSXBW) and VPMADDWD, exact in 32 bits, 64 bytes per
// step, then 16-byte steps and a byte loop.
//
// Polynomial product (AVX-512 VNNI): the shorter list gives up to 256 taps
// per pass, reversed into a stack buffer by a masked load and VPERMB; the
// data, 256 outputs at a time, becomes a table of 4-byte windows (entry s =
// bytes s..s+3 of the data padded with k - 1 zeros in front, XOR 0x80),
// built 16 entries per masked load + VPERMB (masked loads never fault on
// the bytes they don't read, so the padding costs nothing). A block of 128
// outputs is 8 accumulators of 16 x 32 bits, started at the side-sum term
// of the taps it uses (taps whose windows meet only padding are skipped);
// each 4 taps add one VPDPBUSD per accumulator, the taps broadcast and the
// windows read straight from the table (unsigned) or the other way round
// (signed). The sums are added to c with masked loads and stores at the
// end (VPMOVSXDQ first for a 64-bit c). Without AVX-512 VNNI the polynomial
// product goes to the kernel call.
//
// The stack buffer (under 2.8 KB, below RSP) is aligned to 64 bytes. The
// code ends with VZEROUPPER.

#include "vm/globals.h"  // Needed here to get TARGET_ARCH_X64.
#if defined(TARGET_ARCH_X64)

#include "vm/compiler/backend/flow_graph_compiler.h"
#include "vm/compiler/backend/il.h"
#include "vm/compiler/backend/locations.h"
#include "vm/compiler/backend/raya_nest_codegen.h"

#define __ compiler->assembler()->

namespace dart {


namespace {

enum { kMap0F = 1, kMap0F38 = 2, kMap0F3A = 3 };
enum { kPpNone = 0, kPp66 = 1, kPpF3 = 2, kPpF2 = 3 };
enum { k128 = 0, k256 = 1, k512 = 2 };

struct Mem {
  Register base = kNoRegister;
  Register index = kNoRegister;
  int scale = 0;
  int32_t disp = 0;
  intptr_t rip_target = -1;  // a code offset: RIP-relative
};

Mem M(Register base, int32_t disp = 0) {
  Mem m;
  m.base = base;
  m.disp = disp;
  return m;
}

Mem MI(Register base, Register index, int scale, int32_t disp = 0) {
  Mem m;
  m.base = base;
  m.index = index;
  m.scale = scale;
  m.disp = disp;
  return m;
}

Mem Rip(intptr_t target) {
  Mem m;
  m.rip_target = target;
  return m;
}

// EVEX and VEX encodings. Vector registers are numbers 0-31 (EVEX) or 0-15
// (VEX); an `rm` without a Mem is a vector register, a mask register or a
// general register, by the instruction.
class X64 {
 public:
  explicit X64(compiler::Assembler* assembler) : a_(assembler) {}

  void Evex(int map,
            int pp,
            int w,
            int ll,
            int opcode,
            int reg,
            int vvvv,
            int rm,
            const Mem* m,
            int aaa = 0,
            bool z = false,
            bool bcst = false,
            int imm = -1) {
    uint8_t b[16];
    int n = 0;
    int x = 0, bb = 0;
    if (m == nullptr) {
      bb = (rm >> 3) & 1;
      x = (rm >> 4) & 1;
    } else if (m->rip_target < 0) {
      bb = (static_cast<int>(m->base) >> 3) & 1;
      x = m->index != kNoRegister ? (static_cast<int>(m->index) >> 3) & 1 : 0;
    }
    const int r = (reg >> 3) & 1, r2 = (reg >> 4) & 1;
    b[n++] = 0x62;
    b[n++] = ((~r & 1) << 7) | ((~x & 1) << 6) | ((~bb & 1) << 5) |
             ((~r2 & 1) << 4) | map;
    b[n++] = (w << 7) | ((~vvvv & 0xF) << 3) | 0x04 | pp;
    b[n++] = (z ? 0x80 : 0) | (ll << 5) | (bcst ? 0x10 : 0) |
             ((~(vvvv >> 4) & 1) << 3) | aaa;
    b[n++] = opcode;
    Finish(b, n, reg, rm, m, imm);
  }

  // 3-byte VEX (C4).
  void Vex(int map,
           int pp,
           int w,
           int l,
           int opcode,
           int reg,
           int vvvv,
           int rm,
           const Mem* m,
           int imm = -1) {
    uint8_t b[16];
    int n = 0;
    int x = 0, bb = 0;
    if (m == nullptr) {
      bb = (rm >> 3) & 1;
    } else if (m->rip_target < 0) {
      bb = (static_cast<int>(m->base) >> 3) & 1;
      x = m->index != kNoRegister ? (static_cast<int>(m->index) >> 3) & 1 : 0;
    }
    const int r = (reg >> 3) & 1;
    b[n++] = 0xC4;
    b[n++] = ((~r & 1) << 7) | ((~x & 1) << 6) | ((~bb & 1) << 5) | map;
    b[n++] = (w << 7) | ((~vvvv & 0xF) << 3) | (l << 2) | pp;
    b[n++] = opcode;
    Finish(b, n, reg, rm, m, imm);
  }

  // --- AVX-512 (EVEX) ------------------------------------------------------
  void Vmovdqu8Load(int ll, int d, const Mem& m, int k = 0, bool z = false) {
    Evex(kMap0F, kPpF2, 0, ll, 0x6F, d, 0, 0, &m, k, z);
  }
  void Vmovdqu8Store(const Mem& m, int s) {
    Evex(kMap0F, kPpF2, 0, k512, 0x7F, s, 0, 0, &m);
  }
  void Vmovdqu32Load(int d, const Mem& m) {
    Evex(kMap0F, kPpF3, 0, k512, 0x6F, d, 0, 0, &m);
  }
  void Vmovdqu32Store(const Mem& m, int s, int k = 0) {
    Evex(kMap0F, kPpF3, 0, k512, 0x7F, s, 0, 0, &m, k);
  }
  void Vmovdqu64Store(const Mem& m, int s, int k = 0) {
    Evex(kMap0F, kPpF3, 1, k512, 0x7F, s, 0, 0, &m, k);
  }
  void Vmovdqa32(int d, int s) {
    Evex(kMap0F, kPp66, 0, k512, 0x6F, d, 0, s, nullptr);
  }
  void Vpdpbusd(int d, int s1, int s2) {
    Evex(kMap0F38, kPp66, 0, k512, 0x50, d, s1, s2, nullptr);
  }
  void VpdpbusdM(int d, int s1, const Mem& m, bool bcst = false) {
    Evex(kMap0F38, kPp66, 0, k512, 0x50, d, s1, 0, &m, 0, false, bcst);
  }
  void Vpxord(int d, int s1, int s2, int ll = k512) {
    Evex(kMap0F, kPp66, 0, ll, 0xEF, d, s1, s2, nullptr);
  }
  void VpxordM(int d, int s1, const Mem& m) {
    Evex(kMap0F, kPp66, 0, k512, 0xEF, d, s1, 0, &m);
  }
  void VpadddM(int d, int s1, const Mem& m, int k = 0) {
    Evex(kMap0F, kPp66, 0, k512, 0xFE, d, s1, 0, &m, k);
  }
  void Vpaddq(int d, int s1, int s2, int ll = k512) {
    Evex(kMap0F, kPp66, 1, ll, 0xD4, d, s1, s2, nullptr);
  }
  void VpaddqM(int d, int s1, const Mem& m, int k = 0) {
    Evex(kMap0F, kPp66, 1, k512, 0xD4, d, s1, 0, &m, k);
  }
  void Vpsubq(int d, int s1, int s2) {
    Evex(kMap0F, kPp66, 1, k512, 0xFB, d, s1, s2, nullptr);
  }
  void VpsllqImm(int d, int s, int imm) {
    Evex(kMap0F, kPp66, 1, k512, 0x73, 6, d, s, nullptr, 0, false, false, imm);
  }
  void VpbroadcastdGpr(int d, Register r) {
    Evex(kMap0F38, kPp66, 0, k512, 0x7C, d, 0, static_cast<int>(r), nullptr);
  }
  void VpbroadcastdM(int d, const Mem& m) {
    Evex(kMap0F38, kPp66, 0, k512, 0x58, d, 0, 0, &m);
  }
  // zmm d <- ymm s, sign-extended.
  void Vpmovsxdq(int d, int s) {
    Evex(kMap0F38, kPp66, 0, k512, 0x25, d, 0, s, nullptr);
  }
  // ymm d <- the upper half of zmm s.
  void Vextracti64x4Hi(int d, int s) {
    Evex(kMap0F3A, kPp66, 1, k512, 0x3B, s, 0, d, nullptr, 0, false, false, 1);
  }
  // xmm d <- the upper half of ymm s.
  void Vextracti32x4Hi256(int d, int s) {
    Evex(kMap0F3A, kPp66, 0, k256, 0x39, s, 0, d, nullptr, 0, false, false, 1);
  }
  // zmm d <- table[idx] bytes (VBMI).
  void Vpermb(int d, int idx, int table) {
    Evex(kMap0F38, kPp66, 0, k512, 0x8D, d, idx, table, nullptr);
  }
  void Vpsadbw(int d, int s1, int s2) {
    Evex(kMap0F, kPp66, 0, k512, 0xF6, d, s1, s2, nullptr);
  }
  void Vpshufd128(int d, int s, int imm) {
    Evex(kMap0F, kPp66, 0, k128, 0x70, d, 0, s, nullptr, 0, false, false, imm);
  }
  // Mask registers from general registers.
  void Kmovq(int k, Register r) {
    Vex(kMap0F, kPpF2, 1, 0, 0x92, k, 0, static_cast<int>(r), nullptr);
  }
  void Kmovd(int k, Register r) {
    Vex(kMap0F, kPpF2, 0, 0, 0x92, k, 0, static_cast<int>(r), nullptr);
  }
  void Kmovw(int k, Register r) {
    Vex(kMap0F, kPpNone, 0, 0, 0x92, k, 0, static_cast<int>(r), nullptr);
  }

  // --- BMI ------------------------------------------------------------------
  // d = src with bits from `index` up cleared.
  void Bzhi(Register d, Register src, Register index) {
    Vex(kMap0F38, kPpNone, 1, 0, 0xF5, static_cast<int>(d),
        static_cast<int>(index), static_cast<int>(src), nullptr);
  }
  // d = ~s1 & s2.
  void Andn(Register d, Register s1, Register s2) {
    Vex(kMap0F38, kPpNone, 1, 0, 0xF2, static_cast<int>(d),
        static_cast<int>(s1), static_cast<int>(s2), nullptr);
  }

  // --- AVX2 (VEX, registers 0-15) -------------------------------------------
  void Pmovxbw256(bool sgn, int d, const Mem& m) {
    Vex(kMap0F38, kPp66, 0, 1, sgn ? 0x20 : 0x30, d, 0, 0, &m);
  }
  void Pmaddwd256(int d, int s1, int s2) {
    Vex(kMap0F, kPp66, 0, 1, 0xF5, d, s1, s2, nullptr);
  }
  void Paddd256(int d, int s1, int s2) {
    Vex(kMap0F, kPp66, 0, 1, 0xFE, d, s1, s2, nullptr);
  }
  void Paddq(int d, int s1, int s2, int l) {
    Vex(kMap0F, kPp66, 0, l, 0xD4, d, s1, s2, nullptr);
  }
  void Pxor256(int d, int s1, int s2) {
    Vex(kMap0F, kPp66, 0, 1, 0xEF, d, s1, s2, nullptr);
  }
  // ymm d <- xmm s, sign-extended.
  void Pmovsxdq256(int d, int s) {
    Vex(kMap0F38, kPp66, 0, 1, 0x25, d, 0, s, nullptr);
  }
  // xmm d <- the upper half of ymm s.
  void Extracti128Hi(int d, int s) {
    Vex(kMap0F3A, kPp66, 0, 1, 0x39, s, 0, d, nullptr, 1);
  }
  void Pshufd128(int d, int s, int imm) {
    Vex(kMap0F, kPp66, 0, 0, 0x70, d, 0, s, nullptr, imm);
  }
  // r <- the low 64 bits of xmm x.
  void MovqToGpr(Register r, int x) {
    Vex(kMap0F, kPp66, 1, 0, 0x7E, x, 0, static_cast<int>(r), nullptr);
  }
  void Vzeroupper() {
    static const uint8_t b[3] = {0xC5, 0xF8, 0x77};
    a_->RayaEmitBytes(b, 3);
  }

 private:
  void Finish(uint8_t* b, int n, int reg, int rm, const Mem* m, int imm) {
    int disp_at = -1;
    if (m == nullptr) {
      b[n++] = 0xC0 | (reg & 7) << 3 | (rm & 7);
    } else if (m->rip_target >= 0) {
      b[n++] = 0x05 | (reg & 7) << 3;
      disp_at = n;
      n += 4;
    } else {
      const int base = static_cast<int>(m->base) & 7;
      const bool sib = m->index != kNoRegister || base == 4;
      const int mod = (m->disp == 0 && base != 5) ? 0 : 2;
      b[n++] = mod << 6 | (reg & 7) << 3 | (sib ? 4 : base);
      if (sib) {
        const int index =
            m->index != kNoRegister ? static_cast<int>(m->index) & 7 : 4;
        b[n++] = m->scale << 6 | index << 3 | base;
      }
      if (mod == 2) {
        const uint32_t d = static_cast<uint32_t>(m->disp);
        for (int i = 0; i < 4; i++) b[n++] = (d >> (8 * i)) & 0xFF;
      }
    }
    if (imm >= 0) b[n++] = imm;
    if (disp_at >= 0) {
      const intptr_t end = a_->CodeSize() + n;
      const uint32_t d = static_cast<uint32_t>(m->rip_target - end);
      for (int i = 0; i < 4; i++) b[disp_at + i] = (d >> (8 * i)) & 0xFF;
    }
    a_->RayaEmitBytes(b, n);
  }

  compiler::Assembler* a_;
};

// Checks that `obj` is a typed-data list whose class id is in
// [cid, cid + count) and not an unmodifiable view if `writable`; loads its
// length (elements) into `len` and its data address into `ptr` (`ptr` may be
// `obj`). Jumps to `fail` otherwise.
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
  __ subq(tmp, compiler::Immediate(cid));
  __ cmpq(tmp, compiler::Immediate(count));
  __ j(ABOVE_EQUAL, fail);
  if (writable) {
    __ andq(tmp, compiler::Immediate(kNumTypedDataCidRemainders - 1));
    __ cmpq(tmp, compiler::Immediate(kTypedDataCidRemainderUnmodifiable));
    __ j(EQUAL, fail);
  }
  __ LoadCompressedSmiFieldFromOffset(
      len, obj, compiler::target::TypedDataBase::length_offset());
  __ SmiUntag(len);
  __ LoadFieldFromOffset(ptr, obj, compiler::target::PointerBase::data_offset());
}

// `off` >= 0 and `off` + `count` <= `len` (count >= 1, len >= 0).
void CheckRange(FlowGraphCompiler* compiler,
                Register off,
                Register count,
                Register len,
                Register tmp,
                compiler::Label* fail) {
  __ testq(off, off);
  __ j(SIGN, fail);
  __ movq(tmp, len);
  __ subq(tmp, count);
  __ cmpq(off, tmp);
  __ j(GREATER, fail);
}

// zmm acc64 += the 16 signed 32-bit lanes of zmm v, widened; v = 0.
void FoldInto64(X64* x, int acc64, int v, int t) {
  x->Vpmovsxdq(t, v);
  x->Vpaddq(acc64, acc64, t);
  x->Vextracti64x4Hi(t, v);
  x->Vpmovsxdq(t, t);
  x->Vpaddq(acc64, acc64, t);
  x->Vpxord(v, v, v);
}

// rax = the sum of zmm v's 8 64-bit lanes (v and t are clobbered).
void Sum64(X64* x, Register r, int v, int t) {
  x->Vextracti64x4Hi(t, v);
  x->Vpaddq(v, v, t, k256);
  x->Vextracti32x4Hi256(t, v);
  x->Vpaddq(v, v, t, k128);
  x->Vpshufd128(t, v, 0x4E);
  x->Vpaddq(v, v, t, k128);
  x->MovqToGpr(r, v);
}

void EmitDot(FlowGraphCompiler* compiler, RayaNestInstr* instr) {
  X64 x(compiler->assembler());
  const bool sgn = (instr->code() & RayaNestInstr::kSignedBytes) != 0;
  const intptr_t cid = sgn ? kTypedDataInt8ArrayCid : kTypedDataUint8ArrayCid;
  const intptr_t cids = sgn ? kNumTypedDataCidRemainders
                            : 2 * kNumTypedDataCidRemainders;
  // In: RDI a, RSI b, RDX n, RCX aOff, R8 bOff, R9 cpu. Out: RAX.
  compiler::Label fail, done, avx512, avx2;
  __ testq(R9, compiler::Immediate((1 << RayaNestCodegen::kX64Avx512Vnni) |
                         (1 << RayaNestCodegen::kX64Avx2)));
  __ j(ZERO, &fail);
  CheckList(compiler, RDI, cid, cids, false, R10, RAX, RBX, &fail);
  CheckList(compiler, RSI, cid, cids, false, R12, R13, RBX, &fail);
  __ cmpq(RDX, compiler::Immediate(0));
  __ j(LESS_EQUAL, &fail);
  CheckRange(compiler, RCX, RDX, RAX, RBX, &fail);
  CheckRange(compiler, R8, RDX, R13, RBX, &fail);
  __ addq(R10, RCX);  // a
  __ addq(R12, R8);   // b
  __ movq(RCX, RDX);  // bytes left
  __ testq(R9, compiler::Immediate(1 << RayaNestCodegen::kX64Avx512Vnni));
  __ j(NOT_ZERO, &avx512);
  __ jmp(&avx2);

  // AVX-512 VNNI. zmm0-3 sums (32-bit), zmm4 their 64-bit folds; zmm9 the
  // side sum in 64-bit lanes (VPSADBW against zero, zmm11); zmm6 bytes of
  // 0x80.
  __ Bind(&avx512);
  {
    compiler::Label big, block, tail, tail_full, tail_mask, tail_next, sums;
    for (int i = 0; i < 5; i++) x.Vpxord(i, i, i);
    x.Vpxord(9, 9, 9);
    x.Vpxord(11, 11, 11);
    __ LoadImmediate(RAX, 0x80808080);
    x.VpbroadcastdGpr(6, RAX);
    __ Bind(&big);
    __ cmpq(RCX, compiler::Immediate(256));
    __ j(LESS, &tail);
    // This block: min(left / 256, 16384) steps.
    __ movq(RBX, RCX);
    __ shrq(RBX, compiler::Immediate(8));
    __ cmpq(RBX, compiler::Immediate(16384));
    {
      compiler::Label le;
      __ j(LESS_EQUAL, &le);
      __ movq(RBX, compiler::Immediate(16384));
      __ Bind(&le);
    }
    __ movq(RAX, RBX);
    __ shlq(RAX, compiler::Immediate(8));
    __ subq(RCX, RAX);
    __ Bind(&block);
    for (int v = 0; v < 4; v++) {
      if (sgn) {
        x.VpxordM(16 + v, 6, M(R10, 64 * v));          // a + 128 (unsigned)
        x.Vmovdqu8Load(k512, 20 + v, M(R12, 64 * v));  // b (signed)
        x.Vpdpbusd(v, 16 + v, 20 + v);
        x.Vpxord(24 + v, 20 + v, 6);  // b + 128: its sum is sum(b) + 128 n
        x.Vpsadbw(24 + v, 24 + v, 11);
        x.Vpaddq(9, 9, 24 + v);
      } else {
        x.Vmovdqu8Load(k512, 16 + v, M(R10, 64 * v));  // a (unsigned)
        x.VpxordM(20 + v, 6, M(R12, 64 * v));          // b - 128 (signed)
        x.Vpdpbusd(v, 16 + v, 20 + v);
        x.Vpsadbw(24 + v, 16 + v, 11);  // sum of a
        x.Vpaddq(9, 9, 24 + v);
      }
    }
    __ addq(R10, compiler::Immediate(256));
    __ addq(R12, compiler::Immediate(256));
    __ decq(RBX);
    __ j(NOT_ZERO, &block);
    for (int v = 0; v < 4; v++) FoldInto64(&x, 4, v, 8);
    __ jmp(&big);
    // Under 256 bytes left: 64-byte steps, the last one masked.
    __ Bind(&tail);
    __ testq(RCX, RCX);
    __ j(ZERO, &sums);
    __ movq(RAX, compiler::Immediate(-1));
    __ cmpq(RCX, compiler::Immediate(64));
    __ j(GREATER_EQUAL, &tail_full);
    x.Bzhi(RAX, RAX, RCX);
    __ Bind(&tail_full);
    x.Kmovq(1, RAX);
    if (sgn) {
      x.Vmovdqu8Load(k512, 16, M(R10), 1, true);
      x.Vpxord(16, 16, 6);  // masked-off a: 128, times b = 0
      x.Vmovdqu8Load(k512, 20, M(R12), 1, true);
      x.Vpdpbusd(0, 16, 20);
      // b + 128 on the loaded bytes only, for the side sum: XOR, then zero
      // the other bytes with a byte-masked move (VPXORD masks dwords).
      x.Vpxord(24, 20, 6);
      x.Evex(kMap0F, kPpF2, 0, k512, 0x6F, 24, 0, 24, nullptr, 1, true);
      x.Vpsadbw(24, 24, 11);
      x.Vpaddq(9, 9, 24);
    } else {
      x.Vmovdqu8Load(k512, 16, M(R10), 1, true);
      x.Vmovdqu8Load(k512, 20, M(R12), 1, true);
      x.Vpxord(20, 20, 6);  // masked-off b: -128, times a = 0
      x.Vpdpbusd(0, 16, 20);
      x.Vpsadbw(24, 16, 11);
      x.Vpaddq(9, 9, 24);
    }
    __ addq(R10, compiler::Immediate(64));
    __ addq(R12, compiler::Immediate(64));
    __ subq(RCX, compiler::Immediate(64));
    __ j(GREATER, &tail);
    __ Bind(&sums);
    FoldInto64(&x, 4, 0, 8);
    Sum64(&x, RBX, 9, 8);  // the side sum
    Sum64(&x, RAX, 4, 8);
    x.Vzeroupper();
    if (sgn) {
      // sum(a b) = sum((a + 128) b) - 128 sum(b); sum(b) = RBX - 128 n.
      __ movq(RCX, RDX);
      __ shlq(RCX, compiler::Immediate(7));
      __ subq(RBX, RCX);
      __ shlq(RBX, compiler::Immediate(7));
      __ subq(RAX, RBX);
    } else {
      // sum(a b) = sum(a (b - 128)) + 128 sum(a).
      __ shlq(RBX, compiler::Immediate(7));
      __ addq(RAX, RBX);
    }
    __ jmp(&done);
  }

  // AVX2: bytes widened to 16 bits, VPMADDWD (two products per 32-bit lane,
  // at most 2 * 65025 each), ymm0-3 sums, ymm4 their 64-bit folds.
  __ Bind(&avx2);
  {
    compiler::Label big, block, tail16, reduce, scalar, scalar_done;
    for (int i = 0; i < 5; i++) x.Pxor256(i, i, i);
    __ Bind(&big);
    __ cmpq(RCX, compiler::Immediate(64));
    __ j(LESS, &tail16);
    __ movq(RBX, RCX);
    __ shrq(RBX, compiler::Immediate(6));
    __ cmpq(RBX, compiler::Immediate(16384));
    {
      compiler::Label le;
      __ j(LESS_EQUAL, &le);
      __ movq(RBX, compiler::Immediate(16384));
      __ Bind(&le);
    }
    __ movq(RAX, RBX);
    __ shlq(RAX, compiler::Immediate(6));
    __ subq(RCX, RAX);
    __ Bind(&block);
    for (int v = 0; v < 4; v++) {
      x.Pmovxbw256(sgn, 8, M(R10, 16 * v));
      x.Pmovxbw256(sgn, 9, M(R12, 16 * v));
      x.Pmaddwd256(8, 8, 9);
      x.Paddd256(v, v, 8);
    }
    __ addq(R10, compiler::Immediate(64));
    __ addq(R12, compiler::Immediate(64));
    __ decq(RBX);
    __ j(NOT_ZERO, &block);
    for (int v = 0; v < 4; v++) {
      x.Pmovsxdq256(8, v);
      x.Paddq(4, 4, 8, 1);
      x.Extracti128Hi(8, v);
      x.Pmovsxdq256(8, 8);
      x.Paddq(4, 4, 8, 1);
      x.Pxor256(v, v, v);
    }
    __ jmp(&big);
    __ Bind(&tail16);  // at most 3 steps of 16
    __ cmpq(RCX, compiler::Immediate(16));
    __ j(LESS, &reduce);
    x.Pmovxbw256(sgn, 8, M(R10));
    x.Pmovxbw256(sgn, 9, M(R12));
    x.Pmaddwd256(8, 8, 9);
    x.Paddd256(0, 0, 8);
    __ addq(R10, compiler::Immediate(16));
    __ addq(R12, compiler::Immediate(16));
    __ subq(RCX, compiler::Immediate(16));
    __ jmp(&tail16);
    __ Bind(&reduce);
    x.Pmovsxdq256(8, 0);
    x.Paddq(4, 4, 8, 1);
    x.Extracti128Hi(8, 0);
    x.Pmovsxdq256(8, 8);
    x.Paddq(4, 4, 8, 1);
    x.Extracti128Hi(8, 4);
    x.Paddq(4, 4, 8, 0);
    x.Pshufd128(8, 4, 0x4E);
    x.Paddq(4, 4, 8, 0);
    x.MovqToGpr(RAX, 4);
    x.Vzeroupper();
    __ Bind(&scalar);
    __ testq(RCX, RCX);
    __ j(ZERO, &scalar_done);
    if (sgn) {
      __ movsxb(RBX, compiler::Address(R10, 0));
      __ movsxb(R13, compiler::Address(R12, 0));
    } else {
      __ movzxb(RBX, compiler::Address(R10, 0));
      __ movzxb(R13, compiler::Address(R12, 0));
    }
    __ imulq(RBX, R13);
    __ addq(RAX, RBX);
    __ incq(R10);
    __ incq(R12);
    __ decq(RCX);
    __ jmp(&scalar);
    __ Bind(&scalar_done);
    __ jmp(&done);
  }

  __ Bind(&fail);
  __ movq(RAX, compiler::Immediate(kMinInt64));
  __ Bind(&done);
}

// Stack buffer layout (offsets from the 64-byte aligned RSP).
constexpr int32_t kTapsAt = 0;   // R: 256 bytes
constexpr int32_t kSlotsAt = 256;  // 8 slots of 8 bytes
constexpr int32_t kOldRsp = kSlotsAt + 0;
constexpr int32_t kTapsPtr = kSlotsAt + 8;  // A
constexpr int32_t kTapsLen = kSlotsAt + 16;  // N
constexpr int32_t kDst = kSlotsAt + 24;      // D
constexpr int32_t kPass = kSlotsAt + 32;     // I0
constexpr int32_t kTaps16 = kSlotsAt + 40;   // K16
constexpr int32_t kTableLen = kSlotsAt + 48;  // E: kSeg + K16 + 64
constexpr int32_t kPrefixAt = 320;  // side-sum prefixes: 65 int32
constexpr int32_t kTableAt = 640;   // the window table: E <= 576 entries
constexpr int32_t kFrame = 3008;    // >= kTableAt + 4 * 576, plus room to align

void EmitPoly(FlowGraphCompiler* compiler, RayaNestInstr* instr) {
  X64 x(compiler->assembler());
  const bool sgn = (instr->code() & RayaNestInstr::kSignedBytes) != 0;
  const bool wide = (instr->code() & RayaNestInstr::kWideDst) != 0;
  const intptr_t cid = sgn ? kTypedDataInt8ArrayCid : kTypedDataUint8ArrayCid;
  const intptr_t cids = sgn ? kNumTypedDataCidRemainders
                            : 2 * kNumTypedDataCidRemainders;
  const intptr_t dcid = wide ? kTypedDataInt64ArrayCid : kTypedDataInt32ArrayCid;
  const ScaleFactor dscale = wide ? TIMES_8 : TIMES_4;
  const int32_t kTaps = RayaNestCodegen::kPolyTaps;
  const int32_t kSeg = RayaNestCodegen::kPolySegment;
  // In: RDI dst, RSI x, RDX y, RCX n, R8 m, R9 dOff, R10 xOff, RBX yOff,
  // R12 cpu. Out: RAX.
  compiler::Label fail, done, ok_x, ok_y, no_swap, consts;
  __ testq(R12, compiler::Immediate(1 << RayaNestCodegen::kX64Avx512Vnni));
  __ j(ZERO, &fail);
  __ cmpq(RCX, compiler::Immediate(0));
  __ j(LESS_EQUAL, &fail);
  __ cmpq(R8, compiler::Immediate(0));
  __ j(LESS_EQUAL, &fail);
  CheckList(compiler, RSI, cid, cids, false, RSI, R13, RAX, &fail);
  CheckRange(compiler, R10, RCX, R13, RAX, &fail);
  __ addq(RSI, R10);  // x
  CheckList(compiler, RDX, cid, cids, false, RDX, R13, RAX, &fail);
  CheckRange(compiler, RBX, R8, R13, RAX, &fail);
  __ addq(RDX, RBX);  // y
  CheckList(compiler, RDI, dcid, 2 * kNumTypedDataCidRemainders, true, RDI,
            R13, RAX, &fail);
  __ leaq(R10, compiler::Address(RCX, R8, TIMES_1, -1));  // outputs: n + m - 1
  CheckRange(compiler, R9, R10, R13, RAX, &fail);
  __ leaq(RDI, compiler::Address(RDI, R9, dscale, 0));  // c (output 0)
  // c's bytes must overlap neither source.
  __ leaq(RBX, compiler::Address(RDI, R10, dscale, 0));  // c's end
  __ leaq(RAX, compiler::Address(RSI, RCX, TIMES_1, 0));
  __ cmpq(RDI, RAX);
  __ j(ABOVE_EQUAL, &ok_x);
  __ cmpq(RSI, RBX);
  __ j(BELOW, &fail);
  __ Bind(&ok_x);
  __ leaq(RAX, compiler::Address(RDX, R8, TIMES_1, 0));
  __ cmpq(RDI, RAX);
  __ j(ABOVE_EQUAL, &ok_y);
  __ cmpq(RDX, RBX);
  __ j(BELOW, &fail);
  __ Bind(&ok_y);
  // Taps: the shorter.
  __ cmpq(RCX, R8);
  __ j(LESS_EQUAL, &no_swap);
  __ xchgq(RSI, RDX);
  __ xchgq(RCX, R8);
  __ Bind(&no_swap);

  // Constants, in the code: the window table's byte picks (entry k of 16:
  // bytes k..k+3) and a byte reversal.
  intptr_t picks_at, reverse_at;
  __ jmp(&consts);
  {
    uint8_t c[128];
    for (int k = 0; k < 16; k++) {
      for (int j = 0; j < 4; j++) c[4 * k + j] = k + j;
    }
    for (int j = 0; j < 64; j++) c[64 + j] = 63 - j;
    picks_at = __ CodeSize();
    reverse_at = picks_at + 64;
    compiler->assembler()->RayaEmitBytes(c, 128);
  }
  __ Bind(&consts);

  // The stack buffer.
  __ movq(RAX, RSP);
  __ subq(RSP, compiler::Immediate(kFrame));
  __ andq(RSP, compiler::Immediate(-64));
  __ movq(compiler::Address(RSP, kOldRsp), RAX);
  __ movq(compiler::Address(RSP, kTapsPtr), RSI);
  __ movq(compiler::Address(RSP, kTapsLen), RCX);
  __ movq(compiler::Address(RSP, kDst), RDI);
  __ movq(compiler::Address(RSP, kPass), compiler::Immediate(0));
  // zmm6 bytes of 0x80; zmm7 the picks; zmm10 the reversal; zmm8 zero.
  __ LoadImmediate(RAX, 0x80808080);
  x.VpbroadcastdGpr(6, RAX);
  x.Vmovdqu8Load(k512, 7, Rip(picks_at));
  x.Vmovdqu8Load(k512, 10, Rip(reverse_at));
  x.Vpxord(8, 8, 8);

  // Registers through a pass: RDX data (B), R8 its length (M), RDI c at this
  // pass's first output, R10 taps this pass (K), R12 outputs this pass (LC),
  // R13 first output of the segment (SEG), RBX first output of the block.
  const Register B = RDX, MLEN = R8, DP = RDI, K = R10, LC = R12, SEG = R13,
                 P0 = RBX;
  compiler::Label pass, seg, table, table_slow, table_mask, block, groups, full, store,
      next, seg_next;
  __ Bind(&pass);
  x.Vpxord(8, 8, 8);  // zero again: the 64-bit stores use zmm8
  // K = min(kTaps, N - I0); K16 = (K + 15) & -16; E = kSeg + K16 + 64.
  __ movq(K, compiler::Address(RSP, kTapsLen));
  __ subq(K, compiler::Address(RSP, kPass));
  __ cmpq(K, compiler::Immediate(kTaps));
  {
    compiler::Label le;
    __ j(LESS_EQUAL, &le);
    __ movq(K, compiler::Immediate(kTaps));
    __ Bind(&le);
  }
  __ leaq(RAX, compiler::Address(K, 15));
  __ andq(RAX, compiler::Immediate(-16));
  __ movq(compiler::Address(RSP, kTaps16), RAX);
  __ addq(RAX, compiler::Immediate(kSeg + 64));
  __ movq(compiler::Address(RSP, kTableLen), RAX);
  __ leaq(LC, compiler::Address(K, MLEN, TIMES_1, -1));
  __ movq(RAX, compiler::Address(RSP, kPass));
  __ movq(DP, compiler::Address(RSP, kDst));
  __ leaq(DP, compiler::Address(DP, RAX, dscale, 0));
  // R[t] = A[I0 + K - 1 - t] for t < K, else 0: for each 64 bytes of R, a
  // masked load of the 64 bytes ending at A[I0 + K - 1 - t0], reversed.
  for (int t0 = 0; t0 < kTaps; t0 += 64) {
    compiler::Label skip, store_r, full_r;
    __ cmpq(K, compiler::Immediate(t0));
    __ j(LESS_EQUAL, &skip);
    __ movq(RCX, K);
    __ subq(RCX, compiler::Immediate(t0));  // c = min(64, K - t0) valid bytes
    __ movq(RAX, compiler::Immediate(-1));
    __ cmpq(RCX, compiler::Immediate(64));
    __ j(GREATER_EQUAL, &full_r);
    __ negq(RCX);
    __ addq(RCX, compiler::Immediate(64));  // 64 - c
    __ shlq(RAX, RCX);            // the top c bytes
    __ Bind(&full_r);
    x.Kmovq(1, RAX);
    __ movq(RAX, compiler::Address(RSP, kTapsPtr));
    __ addq(RAX, compiler::Address(RSP, kPass));
    __ addq(RAX, K);  // A + I0 + K
    x.Vmovdqu8Load(k512, 16, M(RAX, -64 - t0), 1, true);
    x.Vpermb(16, 10, 16);
    x.Vmovdqu8Store(M(RSP, kTapsAt + t0), 16);
    __ jmp(&store_r);
    __ Bind(&skip);
    x.Vmovdqu8Store(M(RSP, kTapsAt + t0), 8);
    __ Bind(&store_r);
  }
  // The side-sum terms: PS[g] = 128 * sum(R[t], t < 4 g) for g <= K16 / 4
  // (unsigned taps: added; signed: taken off), so a block that does groups
  // [glo, ghi) starts its sums at PS[ghi] - PS[glo].
  {
    compiler::Label loop, done;
    __ movq(R9, compiler::Address(RSP, kTaps16));
    __ shrq(R9, compiler::Immediate(2));  // G
    __ movq(RAX, compiler::Immediate(0));
    __ movq(RCX, compiler::Immediate(0));
    __ Bind(&loop);
    __ movq(RSI, RAX);
    __ shlq(RSI, compiler::Immediate(7));
    if (sgn) __ negq(RSI);
    __ movl(compiler::Address(RSP, RCX, TIMES_4, kPrefixAt), RSI);
    __ cmpq(RCX, R9);
    __ j(GREATER_EQUAL, &done);
    for (int j = 0; j < 4; j++) {
      if (sgn) {
        __ movsxb(R11, compiler::Address(RSP, RCX, TIMES_4, kTapsAt + j));
      } else {
        __ movzxb(R11, compiler::Address(RSP, RCX, TIMES_4, kTapsAt + j));
      }
      __ addq(RAX, R11);
    }
    __ incq(RCX);
    __ jmp(&loop);
    __ Bind(&done);
  }

  __ movq(SEG, compiler::Immediate(0));
  __ Bind(&seg);
  // The window table: entry e (e < E) = bytes q..q+3 of the data, q = SEG +
  // e - (K - 1), 0 outside [0, M), XOR 0x80. 16 entries per masked 32-byte
  // load: RAX e, RCX q, RSI the mask.
  __ movq(RCX, SEG);
  __ subq(RCX, K);
  __ incq(RCX);
  __ movq(RAX, compiler::Immediate(0));
  __ Bind(&table);
  __ testq(RCX, RCX);
  __ j(SIGN, &table_slow);
  __ leaq(RSI, compiler::Address(RCX, 32));
  __ cmpq(RSI, MLEN);
  __ j(GREATER, &table_slow);
  __ LoadImmediate(RSI, 0xFFFFFFFF);
  __ jmp(&table_mask);
  __ Bind(&table_slow);
  {
    // hi = clamp(M - q, 0, 32), lo = clamp(-q, 0, 32); mask = bits [lo, hi).
    compiler::Label h1, h2, l1, l2;
    __ movq(RSI, MLEN);
    __ subq(RSI, RCX);
    __ cmpq(RSI, compiler::Immediate(32));
    __ j(LESS_EQUAL, &h1);
    __ movq(RSI, compiler::Immediate(32));
    __ Bind(&h1);
    __ testq(RSI, RSI);
    __ j(GREATER, &h2);
    __ movq(RSI, compiler::Immediate(0));
    __ Bind(&h2);
    __ movq(R9, RCX);
    __ negq(R9);
    __ testq(R9, R9);
    __ j(GREATER, &l1);
    __ movq(R9, compiler::Immediate(0));
    __ Bind(&l1);
    __ cmpq(R9, compiler::Immediate(32));
    __ j(LESS_EQUAL, &l2);
    __ movq(R9, compiler::Immediate(32));
    __ Bind(&l2);
    __ movq(R11, compiler::Immediate(-1));
    x.Bzhi(RSI, R11, RSI);  // bits below hi
    x.Bzhi(R9, R11, R9);    // bits below lo
    x.Andn(RSI, R9, RSI);
  }
  __ Bind(&table_mask);
  x.Kmovd(1, RSI);
  x.Vmovdqu8Load(k256, 16, MI(B, RCX, TIMES_1), 1, true);
  x.Vpermb(17, 7, 16);
  x.Vpxord(17, 17, 6);
  x.Vmovdqu32Store(MI(RSP, RAX, TIMES_4, kTableAt), 17);
  __ addq(RAX, compiler::Immediate(16));
  __ addq(RCX, compiler::Immediate(16));
  __ cmpq(RAX, compiler::Address(RSP, kTableLen));
  __ j(LESS, &table);

  // Blocks of 128 outputs: 8 accumulators.
  static const int kAcc[8] = {0, 1, 2, 3, 12, 13, 14, 15};
  __ movq(P0, SEG);
  __ Bind(&block);
  // Groups of 4 taps [glo, ghi) whose windows meet the data (the others
  // read only padding and add nothing): glo = max(0, ceil((K - 131 - P0) /
  // 4)), ghi = min(K16 / 4, (K + M - 2 - P0) / 4 + 1).
  {
    compiler::Label lo_ok, hi_ok;
    __ movq(RCX, K);
    __ subq(RCX, P0);
    __ subq(RCX, compiler::Immediate(128));
    __ j(GREATER, &lo_ok);
    __ movq(RCX, compiler::Immediate(0));
    __ Bind(&lo_ok);
    __ sarq(RCX, compiler::Immediate(2));  // glo
    __ leaq(R9, compiler::Address(K, MLEN, TIMES_1, -2));
    __ subq(R9, P0);
    __ shrq(R9, compiler::Immediate(2));
    __ incq(R9);
    __ movq(RAX, compiler::Address(RSP, kTaps16));
    __ shrq(RAX, compiler::Immediate(2));
    __ cmpq(R9, RAX);
    __ j(LESS_EQUAL, &hi_ok);
    __ movq(R9, RAX);
    __ Bind(&hi_ok);  // R9 = ghi
    __ movl(RSI, compiler::Address(RSP, R9, TIMES_4, kPrefixAt));
    __ subl(RSI, compiler::Address(RSP, RCX, TIMES_4, kPrefixAt));
    __ subq(R9, RCX);  // groups to do
    __ j(LESS_EQUAL, &next);
    x.VpbroadcastdGpr(5, RSI);
  }
  for (int v = 0; v < 8; v++) x.Vmovdqa32(kAcc[v], 5);
  // RAX the table at P0 + 4 glo, R11 the taps at 4 glo, RCX the groups.
  __ movq(RAX, P0);
  __ subq(RAX, SEG);
  __ leaq(RAX, compiler::Address(RSP, RAX, TIMES_4, kTableAt));
  __ shlq(RCX, compiler::Immediate(2));
  __ leaq(R11, compiler::Address(RSP, RCX, TIMES_1, kTapsAt));
  __ leaq(RAX, compiler::Address(RAX, RCX, TIMES_4, 0));
  __ movq(RCX, R9);
  __ Bind(&groups);
  if (sgn) {
    for (int v = 0; v < 8; v++) {
      x.Vmovdqu32Load(16 + v, M(RAX, 64 * v));
      x.VpdpbusdM(kAcc[v], 16 + v, M(R11), /*bcst=*/true);
    }
  } else {
    x.VpbroadcastdM(24, M(R11));
    for (int v = 0; v < 8; v++) x.VpdpbusdM(kAcc[v], 24, M(RAX, 64 * v));
  }
  __ addq(RAX, compiler::Immediate(16));
  __ addq(R11, compiler::Immediate(4));
  __ decq(RCX);
  __ j(NOT_ZERO, &groups);
  // Add the sums to c[P0 ...]: RSI there, RAX outputs left.
  __ leaq(RSI, compiler::Address(DP, P0, dscale, 0));
  __ movq(RAX, LC);
  __ subq(RAX, P0);
  __ cmpq(RAX, compiler::Immediate(128));
  __ j(GREATER_EQUAL, &full);
  // Masked: RAX < 128 outputs. Vector v gets min(16, RAX - 16 v) of them.
  for (int v = 0; v < 8; v++) {
    compiler::Label have;
    __ movq(RCX, RAX);
    __ subq(RCX, compiler::Immediate(16 * v));
    __ j(LESS_EQUAL, &next);
    __ movq(R11, compiler::Immediate(0xFFFF));
    __ cmpq(RCX, compiler::Immediate(16));
    __ j(GREATER_EQUAL, &have);
    __ movq(R11, compiler::Immediate(-1));
    x.Bzhi(R11, R11, RCX);
    __ Bind(&have);
    const int acc = kAcc[v];
    if (wide) {
      for (int h = 0; h < 2; h++) {
        __ movq(RCX, R11);
        if (h == 1) __ shrq(RCX, compiler::Immediate(8));
        x.Kmovw(1, RCX);
        if (h == 0) {
          x.Vpmovsxdq(8, acc);
        } else {
          x.Vextracti64x4Hi(8, acc);
          x.Vpmovsxdq(8, 8);
        }
        x.VpaddqM(8, 8, M(RSI, 128 * v + 64 * h), 1);
        x.Vmovdqu64Store(M(RSI, 128 * v + 64 * h), 8, 1);
      }
    } else {
      x.Kmovw(1, R11);
      x.VpadddM(acc, acc, M(RSI, 64 * v), 1);
      x.Vmovdqu32Store(M(RSI, 64 * v), acc, 1);
    }
  }
  __ jmp(&next);
  __ Bind(&full);
  for (int v = 0; v < 8; v++) {
    const int acc = kAcc[v];
    if (wide) {
      for (int h = 0; h < 2; h++) {
        if (h == 0) {
          x.Vpmovsxdq(8, acc);
        } else {
          x.Vextracti64x4Hi(8, acc);
          x.Vpmovsxdq(8, 8);
        }
        x.VpaddqM(8, 8, M(RSI, 128 * v + 64 * h));
        x.Vmovdqu64Store(M(RSI, 128 * v + 64 * h), 8);
      }
    } else {
      x.VpadddM(acc, acc, M(RSI, 64 * v));
      x.Vmovdqu32Store(M(RSI, 64 * v), acc);
    }
  }
  __ Bind(&next);
  __ addq(P0, compiler::Immediate(128));
  __ cmpq(P0, LC);
  __ j(GREATER_EQUAL, &seg_next);
  __ movq(RAX, P0);
  __ subq(RAX, SEG);
  __ cmpq(RAX, compiler::Immediate(kSeg));
  __ j(LESS, &block);
  __ Bind(&seg_next);
  __ addq(SEG, compiler::Immediate(kSeg));
  __ cmpq(SEG, LC);
  __ j(LESS, &seg);
  // Next pass.
  __ movq(RAX, compiler::Address(RSP, kPass));
  __ addq(RAX, compiler::Immediate(kTaps));
  __ movq(compiler::Address(RSP, kPass), RAX);
  __ cmpq(RAX, compiler::Address(RSP, kTapsLen));
  __ j(LESS, &pass);
  x.Vzeroupper();
  __ movq(RSP, compiler::Address(RSP, kOldRsp));
  __ movq(RAX, compiler::Immediate(1));
  __ jmp(&done);

  __ Bind(&fail);
  __ movq(RAX, compiler::Immediate(0));
  __ Bind(&done);
}

}  // namespace

LocationSummary* RayaNestInstr::MakeLocationSummary(Zone* zone,
                                                    bool opt) const {
  static const Register kDotIn[] = {RDI, RSI, RDX, RCX, R8, R9};
  static const Register kPolyIn[] = {RDI, RSI, RDX, RCX, R8,
                                     R9,  R10, RBX, R12};
  const intptr_t inputs = InputCount();
  const Register* regs = kind() == kDot ? kDotIn : kPolyIn;
  LocationSummary* locs = new (zone)
      LocationSummary(zone, inputs, /*temp_count=*/0, LocationSummary::kCall);
  for (intptr_t i = 0; i < inputs; i++) {
    locs->set_in(i, Location::RegisterLocation(regs[i]));
  }
  locs->set_out(0, Location::RegisterLocation(RAX));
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

#endif  // defined(TARGET_ARCH_X64)
