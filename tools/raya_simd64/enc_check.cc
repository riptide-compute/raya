// Copyright (c) 2026, the Raya project authors. Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

// Raya (SP-040): writes every instruction form raya_vec_x64.cc encodes, one
// per line as "<expected objdump text>\t<hex bytes>", and the bytes alone to
// argv[1]; tools/raya_simd64/enc_check.sh disassembles them with objdump
// and compares. Build: c++ -std=c++17 -I runtime enc_check.cc.

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "vm/compiler/assembler/raya_vec_x64_enc.h"

using namespace dart::raya_x64;  // NOLINT

static std::vector<std::pair<std::string, Bytes>> forms;

static void F(const char* text, const Bytes& b) {
  forms.push_back({text, b});
}

int main(int argc, char** argv) {
  const Mem m1 = M(11, 0x40);         // [r11+0x40]
  const Mem m2 = MI(11, 3, 3, 0x10);  // [r11+rbx*8+0x10]
  const Mem m3 = M(4, 8);             // [rsp+0x8]
  const Mem m4 = M(5, 0);             // [rbp+0x0]
  const Mem m5 = MI(9, 12, 3, 0);     // [r9+r12*8]
  const Mem v1 = VSib(2, 17, 3);      // [rdx+zmm17*8]
  const Mem v2 = VSib(10, 5, 3);      // [r10+ymm5*8]
  // SSE.
  F("addpd %xmm9,%xmm3", Sse(0x66, k0F, false, 0x58, 3, 9, nullptr));
  F("movupd 0x40(%r11),%xmm12", Sse(0x66, k0F, false, 0x10, 12, 0, &m1));
  F("movupd %xmm2,0x10(%r11,%rbx,8)", Sse(0x66, k0F, false, 0x11, 2, 0, &m2));
  F("psllq $0x3f,%xmm7", Sse(0x66, k0F, false, 0x73, 6, 7, nullptr, 63));
  F("pcmpeqq %xmm1,%xmm8", Sse(0x66, k0F38, false, 0x29, 8, 1, nullptr));
  F("roundpd $0x9,%xmm4,%xmm5", Sse(0x66, k0F3A, false, 0x09, 5, 4, nullptr, 9));
  F("cvttsd2si 0x8(%rsp),%r10", Sse(0xF2, k0F, true, 0x2C, 10, 0, &m3));
  F("movq %r13,%xmm6", Sse(0x66, k0F, true, 0x6E, 6, 13, nullptr));
  F("pshufd $0xb1,%xmm3,%xmm10", Sse(0x66, k0F, false, 0x70, 10, 3, nullptr, 0xB1));
  F("cmpunordpd %xmm2,%xmm1", Sse(0x66, k0F, false, 0xC2, 1, 2, nullptr, 3));
  // VEX.
  F("vaddpd %ymm2,%ymm1,%ymm0", Vex(k0F, kPp66, 0, 1, 0x58, 0, 1, 2, nullptr));
  F("vminpd %xmm14,%xmm9,%xmm3", Vex(k0F, kPp66, 0, 0, 0x5D, 3, 9, 14, nullptr));
  F("vmovupd 0x40(%r11),%ymm12", Vex(k0F, kPp66, 0, 1, 0x10, 12, 0, 0, &m1));
  F("vmovupd %ymm3,0x0(%rbp)", Vex(k0F, kPp66, 0, 1, 0x11, 3, 0, 0, &m4));
  F("vmovupd %ymm3,(%r9,%r12,8)", Vex(k0F, kPp66, 0, 1, 0x11, 3, 0, 0, &m5));
  F("vfmadd213pd %ymm3,%ymm2,%ymm1", Vex(k0F38, kPp66, 1, 1, 0xA8, 1, 2, 3, nullptr));
  F("vfmadd213sd %xmm3,%xmm2,%xmm1", Vex(k0F38, kPp66, 1, 0, 0xA9, 1, 2, 3, nullptr));
  F("vpsllq $0x20,%ymm4,%ymm5", Vex(k0F, kPp66, 0, 1, 0x73, 6, 5, 4, nullptr, 32));
  F("vpsrlq $0x1,%ymm4,%ymm5", Vex(k0F, kPp66, 0, 1, 0x73, 2, 5, 4, nullptr, 1));
  F("vcmplt_oqpd %ymm2,%ymm1,%ymm0", Vex(k0F, kPp66, 0, 1, 0xC2, 0, 1, 2, nullptr, 0x11));
  F("vbroadcastsd %xmm7,%ymm8", Vex(k0F38, kPp66, 0, 1, 0x19, 8, 0, 7, nullptr));
  F("vpbroadcastq %xmm7,%ymm8", Vex(k0F38, kPp66, 0, 1, 0x59, 8, 0, 7, nullptr));
  F("vextractf128 $0x1,%ymm3,%xmm9", Vex(k0F3A, kPp66, 0, 1, 0x19, 3, 0, 9, nullptr, 1));
  F("vinsertf128 $0x1,%xmm2,%ymm1,%ymm0", Vex(k0F3A, kPp66, 0, 1, 0x18, 0, 1, 2, nullptr, 1));
  F("vmovddup %xmm6,%xmm1", Vex(k0F, kPpF2, 0, 0, 0x12, 1, 0, 6, nullptr));
  F("vmovq %rax,%xmm9", Vex(k0F, kPp66, 1, 0, 0x6E, 9, 0, 0, nullptr));
  F("vpinsrq $0x1,%r12,%xmm3,%xmm3", Vex(k0F3A, kPp66, 1, 0, 0x22, 3, 3, 12, nullptr, 1));
  F("vpcmpgtq %ymm6,%ymm4,%ymm4", Vex(k0F38, kPp66, 0, 1, 0x37, 4, 4, 6, nullptr));
  F("vptest %ymm5,%ymm4", Vex(k0F38, kPp66, 0, 1, 0x17, 4, 0, 5, nullptr));
  F("vgatherqpd %ymm7,(%r10,%ymm5,8),%ymm1", Vex(k0F38, kPp66, 1, 1, 0x93, 1, 7, 0, &v2));
  F("vcvttsd2si 0x8(%rsp),%r10", Vex(k0F, kPpF2, 1, 0, 0x2C, 10, 0, 0, &m3));
  F("vcvtsi2sd %r9,%xmm15,%xmm15", Vex(k0F, kPpF2, 1, 0, 0x2A, 15, 15, 9, nullptr));
  F("vaddsd %xmm3,%xmm2,%xmm1", Vex(k0F, kPpF2, 0, 0, 0x58, 1, 2, 3, nullptr));
  F("vpandn %ymm4,%ymm3,%ymm2", Vex(k0F, kPp66, 0, 1, 0xDF, 2, 3, 4, nullptr));
  F("kortestb %k1,%k1", Vex(k0F, kPp66, 0, 0, 0x98, 1, 0, 1, nullptr));
  F("kxnorb %k2,%k2,%k2", Vex(k0F, kPp66, 0, 1, 0x46, 2, 2, 2, nullptr));
  // EVEX.
  F("vaddpd %zmm2,%zmm1,%zmm0", Evex(k0F, kPp66, 1, 2, 0x58, 0, 1, 2, nullptr));
  F("vmulpd %zmm19,%zmm14,%zmm9", Evex(k0F, kPp66, 1, 2, 0x59, 9, 14, 19, nullptr));
  F("vmovupd 0x40(%r11),%zmm12", Evex(k0F, kPp66, 1, 2, 0x10, 12, 0, 0, &m1));
  F("vmovupd %zmm3,0x8(%rsp)", Evex(k0F, kPp66, 1, 2, 0x11, 3, 0, 0, &m3));
  F("vmovupd %zmm3,0x0(%rbp)", Evex(k0F, kPp66, 1, 2, 0x11, 3, 0, 0, &m4));
  F("vmovapd %zmm16,%zmm5", Evex(k0F, kPp66, 1, 2, 0x28, 5, 0, 16, nullptr));
  F("vfmadd213pd %zmm3,%zmm2,%zmm1", Evex(k0F38, kPp66, 1, 2, 0xA8, 1, 2, 3, nullptr));
  F("vcmpge_oqpd %zmm16,%zmm4,%k1", Evex(k0F, kPp66, 1, 2, 0xC2, 1, 4, 16, nullptr, 0x1D));
  F("vpmovm2q %k1,%zmm6", Evex(k0F38, kPpF3, 1, 2, 0x38, 6, 0, 1, nullptr));
  F("vpternlogq $0xd8,%zmm3,%zmm2,%zmm1", Evex(k0F3A, kPp66, 1, 2, 0x25, 1, 2, 3, nullptr, 0xD8));
  F("vpternlogq $0xff,%zmm1,%zmm1,%zmm1{%k1}", Evex(k0F3A, kPp66, 1, 2, 0x25, 1, 1, 1, nullptr, 0xFF, 1));
  F("vpsrlq $0x1,%zmm17,%zmm4{%k1}", Evex(k0F, kPp66, 1, 2, 0x73, 2, 4, 17, nullptr, 1, 1));
  F("vpsllq $0x3f,%zmm16,%zmm16", Evex(k0F, kPp66, 1, 2, 0x73, 6, 16, 16, nullptr, 63));
  F("vpsraq $0x6,%zmm2,%zmm3", Evex(k0F, kPp66, 1, 2, 0x72, 4, 3, 2, nullptr, 6));
  F("vpxorq %zmm4,%zmm4,%zmm4{%k2}", Evex(k0F, kPp66, 1, 2, 0xEF, 4, 4, 4, nullptr, -1, 2));
  F("vcvttpd2qq %zmm5,%zmm4", Evex(k0F, kPp66, 1, 2, 0x7A, 4, 0, 5, nullptr));
  F("vcvtqq2pd %zmm5,%zmm4", Evex(k0F, kPpF3, 1, 2, 0xE6, 4, 0, 5, nullptr));
  F("vpmullq %zmm3,%zmm2,%zmm1", Evex(k0F38, kPp66, 1, 2, 0x40, 1, 2, 3, nullptr));
  F("vrndscalepd $0x9,%zmm7,%zmm8", Evex(k0F3A, kPp66, 1, 2, 0x09, 8, 0, 7, nullptr, 9));
  F("vbroadcastsd %xmm6,%zmm1", Evex(k0F38, kPp66, 1, 2, 0x19, 1, 0, 6, nullptr));
  F("vpbroadcastq %r12,%zmm16", Evex(k0F38, kPp66, 1, 2, 0x7C, 16, 0, 12, nullptr));
  F("vpbroadcastq %rax,%ymm17", Evex(k0F38, kPp66, 1, 1, 0x7C, 17, 0, 0, nullptr));
  F("vextractf64x4 $0x1,%zmm3,%ymm18", Evex(k0F3A, kPp66, 1, 2, 0x1B, 3, 0, 18, nullptr, 1));
  F("vextractf64x2 $0x1,%ymm19,%xmm20", Evex(k0F3A, kPp66, 1, 1, 0x19, 19, 0, 20, nullptr, 1));
  F("vinsertf64x4 $0x1,%ymm18,%zmm16,%zmm7", Evex(k0F3A, kPp66, 1, 2, 0x1A, 7, 16, 18, nullptr, 1));
  F("vinsertf64x2 $0x1,%xmm17,%ymm16,%ymm16", Evex(k0F3A, kPp66, 1, 1, 0x18, 16, 16, 17, nullptr, 1));
  F("vpcmpnltuq %zmm16,%zmm17,%k1", Evex(k0F3A, kPp66, 1, 2, 0x1E, 1, 17, 16, nullptr, 5));
  F("vpcmpeqq %zmm3,%zmm2,%k1", Evex(k0F38, kPp66, 1, 2, 0x29, 1, 2, 3, nullptr));
  F("vpcmpgtq %zmm3,%zmm2,%k1", Evex(k0F38, kPp66, 1, 2, 0x37, 1, 2, 3, nullptr));
  F("vgatherqpd (%rdx,%zmm17,8),%zmm6{%k2}", Evex(k0F38, kPp66, 1, 2, 0x93, 6, 0, 0, &v1, -1, 2));
  F("vmovq %xmm16,%r9", Evex(k0F, kPp66, 1, 0, 0x7E, 16, 0, 9, nullptr));
  F("vmovq %r9,%xmm16", Evex(k0F, kPp66, 1, 0, 0x6E, 16, 0, 9, nullptr));
  F("vpinsrq $0x1,%rdx,%xmm16,%xmm16", Evex(k0F3A, kPp66, 1, 0, 0x22, 16, 16, 2, nullptr, 1));
  F("vunpckhpd %xmm17,%xmm17,%xmm18", Evex(k0F, kPp66, 1, 0, 0x15, 18, 17, 17, nullptr));
  F("vaddsd %xmm17,%xmm16,%xmm1", Evex(k0F, kPpF2, 1, 0, 0x58, 1, 16, 17, nullptr));
  F("vpxorq %zmm16,%zmm16,%zmm16", Evex(k0F, kPp66, 1, 2, 0xEF, 16, 16, 16, nullptr));

  FILE* bin = fopen(argv[1], "wb");
  for (auto& f : forms) {
    printf("%s\t", f.first.c_str());
    for (int i = 0; i < f.second.n; i++) printf("%02x ", f.second.b[i]);
    printf("\n");
    fwrite(f.second.b, 1, f.second.n, bin);
  }
  fclose(bin);
  return 0;
}
