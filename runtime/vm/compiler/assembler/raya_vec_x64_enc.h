// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-040): instruction bytes for the float64 / int64 vector code on
// x64: SSE, VEX (AVX, AVX2, FMA) and EVEX (AVX-512 F, DQ, VL) encodings,
// register or memory operands (base + index * scale + disp32, or VSIB for
// gathers). Self-contained (no VM headers), so tools/raya_simd64/enc_check.cc
// can disassemble every form the compiler uses and check it against objdump.
//
// Registers are numbers: vector registers 0-31 (16-31 only with EVEX),
// general registers 0-15 (RAX = 0 ... R15 = 15), mask registers 0-7.

#ifndef RUNTIME_VM_COMPILER_ASSEMBLER_RAYA_VEC_X64_ENC_H_
#define RUNTIME_VM_COMPILER_ASSEMBLER_RAYA_VEC_X64_ENC_H_

#include <stdint.h>

namespace dart {
namespace raya_x64 {

enum OpMap { k0F = 1, k0F38 = 2, k0F3A = 3 };
enum OpPp { kPpNone = 0, kPp66 = 1, kPpF3 = 2, kPpF2 = 3 };

// A memory operand: [base + index * 2^scale + disp]. With vsib, index is a
// vector register (VSIB, gathers).
struct Mem {
  int base = -1;
  int index = -1;
  int scale = 0;
  int32_t disp = 0;
  bool vsib = false;
};

inline Mem M(int base, int32_t disp = 0) {
  Mem m;
  m.base = base;
  m.disp = disp;
  return m;
}

inline Mem MI(int base, int index, int scale, int32_t disp = 0) {
  Mem m;
  m.base = base;
  m.index = index;
  m.scale = scale;
  m.disp = disp;
  return m;
}

inline Mem VSib(int base, int vindex, int scale, int32_t disp = 0) {
  Mem m = MI(base, vindex, scale, disp);
  m.vsib = true;
  return m;
}

// One instruction's bytes.
struct Bytes {
  uint8_t b[16];
  int n = 0;
  void Put(int v) { b[n++] = static_cast<uint8_t>(v); }
  void Put32(int32_t v) {
    for (int i = 0; i < 4; i++) Put((static_cast<uint32_t>(v) >> (8 * i)) & 0xFF);
  }
};

// ModRM, SIB and displacement. `reg` is the ModRM.reg field (a register
// number or an opcode extension); with m == nullptr, `rm` is a register.
// evex: no compressed disp8 (disp8 * N); a displacement is 0 or 32 bits.
inline void ModRM(Bytes* out, int reg, int rm, const Mem* m, bool evex) {
  if (m == nullptr) {
    out->Put(0xC0 | ((reg & 7) << 3) | (rm & 7));
    return;
  }
  const int base = m->base & 7;
  const bool sib = m->index >= 0 || base == 4;
  int mod;
  if (m->disp == 0 && base != 5) {
    mod = 0;
  } else if (!evex && m->disp >= -128 && m->disp <= 127) {
    mod = 1;
  } else {
    mod = 2;
  }
  out->Put((mod << 6) | ((reg & 7) << 3) | (sib ? 4 : base));
  if (sib) {
    const int index = m->index >= 0 ? (m->index & 7) : 4;
    out->Put((m->scale << 6) | (index << 3) | base);
  }
  if (mod == 1) {
    out->Put(m->disp & 0xFF);
  } else if (mod == 2) {
    out->Put32(m->disp);
  }
}

// EVEX. ll: 0 (128), 1 (256), 2 (512). aaa: opmask register (0: none),
// z: zeroing-masking, bcst: embedded broadcast.
inline Bytes Evex(OpMap map,
                  OpPp pp,
                  int w,
                  int ll,
                  int opcode,
                  int reg,
                  int vvvv,
                  int rm,
                  const Mem* m,
                  int imm = -1,
                  int aaa = 0,
                  bool z = false,
                  bool bcst = false) {
  Bytes out;
  int r = (reg >> 3) & 1, r2 = (reg >> 4) & 1;
  int x, b, v2 = (vvvv >> 4) & 1;
  if (m == nullptr) {
    b = (rm >> 3) & 1;
    x = (rm >> 4) & 1;
  } else {
    b = m->base >= 0 ? (m->base >> 3) & 1 : 0;
    x = m->index >= 0 ? (m->index >> 3) & 1 : 0;
    if (m->vsib) v2 = (m->index >> 4) & 1;
  }
  out.Put(0x62);
  out.Put(((~r & 1) << 7) | ((~x & 1) << 6) | ((~b & 1) << 5) |
          ((~r2 & 1) << 4) | map);
  out.Put((w << 7) | ((~vvvv & 0xF) << 3) | 0x04 | pp);
  out.Put((z ? 0x80 : 0) | (ll << 5) | (bcst ? 0x10 : 0) | ((~v2 & 1) << 3) |
          aaa);
  out.Put(opcode);
  ModRM(&out, reg, rm, m, /*evex=*/true);
  if (imm >= 0) out.Put(imm);
  return out;
}

// 3-byte VEX (C4). l: 0 (128) or 1 (256).
inline Bytes Vex(OpMap map,
                 OpPp pp,
                 int w,
                 int l,
                 int opcode,
                 int reg,
                 int vvvv,
                 int rm,
                 const Mem* m,
                 int imm = -1) {
  Bytes out;
  int r = (reg >> 3) & 1, x = 0, b;
  if (m == nullptr) {
    b = (rm >> 3) & 1;
  } else {
    b = m->base >= 0 ? (m->base >> 3) & 1 : 0;
    x = m->index >= 0 ? (m->index >> 3) & 1 : 0;
  }
  out.Put(0xC4);
  out.Put(((~r & 1) << 7) | ((~x & 1) << 6) | ((~b & 1) << 5) | map);
  out.Put((w << 7) | ((~vvvv & 0xF) << 3) | (l << 2) | pp);
  out.Put(opcode);
  ModRM(&out, reg, rm, m, /*evex=*/false);
  if (imm >= 0) out.Put(imm);
  return out;
}

// Legacy SSE: [prefix] [REX] 0F [38 | 3A] opcode ModRM [imm8]. prefix: 0x66,
// 0xF2, 0xF3 or -1.
inline Bytes Sse(int prefix,
                 OpMap map,
                 bool rex_w,
                 int opcode,
                 int reg,
                 int rm,
                 const Mem* m,
                 int imm = -1) {
  Bytes out;
  if (prefix >= 0) out.Put(prefix);
  int b, x = 0;
  if (m == nullptr) {
    b = (rm >> 3) & 1;
  } else {
    b = m->base >= 0 ? (m->base >> 3) & 1 : 0;
    x = m->index >= 0 ? (m->index >> 3) & 1 : 0;
  }
  const int rex = (rex_w ? 8 : 0) | (((reg >> 3) & 1) << 2) | (x << 1) | b;
  if (rex != 0) out.Put(0x40 | rex);
  out.Put(0x0F);
  if (map == k0F38) out.Put(0x38);
  if (map == k0F3A) out.Put(0x3A);
  out.Put(opcode);
  ModRM(&out, reg, rm, m, /*evex=*/false);
  if (imm >= 0) out.Put(imm);
  return out;
}

// An integer instruction: [REX.W] opcode ModRM [imm32] (one-byte opcode).
inline Bytes Gpr(int opcode, int reg, int rm, const Mem* m, bool rex_w = true) {
  Bytes out;
  int b, x = 0;
  if (m == nullptr) {
    b = (rm >> 3) & 1;
  } else {
    b = m->base >= 0 ? (m->base >> 3) & 1 : 0;
    x = m->index >= 0 ? (m->index >> 3) & 1 : 0;
  }
  const int rex = (rex_w ? 8 : 0) | (((reg >> 3) & 1) << 2) | (x << 1) | b;
  if (rex != 0) out.Put(0x40 | rex);
  out.Put(opcode);
  ModRM(&out, reg, rm, m, /*evex=*/false);
  return out;
}

}  // namespace raya_x64
}  // namespace dart

#endif  // RUNTIME_VM_COMPILER_ASSEMBLER_RAYA_VEC_X64_ENC_H_
