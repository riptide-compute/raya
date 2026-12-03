// Copyright (c) 2014, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#ifndef RUNTIME_VM_CPU_X64_H_
#define RUNTIME_VM_CPU_X64_H_

#if !defined(RUNTIME_VM_CPU_H_)
#error Do not include cpu_x64.h directly; use cpu.h instead.
#endif

#include "vm/allocation.h"
#include "vm/flags.h"

namespace dart {

DECLARE_FLAG(bool, use_sse41);

class HostCPUFeatures : public AllStatic {
 public:
  static void Init();
  static void Cleanup();
  static const char* hardware() {
    DEBUG_ASSERT(initialized_);
    return hardware_;
  }
  static bool sse2_supported() {
    DEBUG_ASSERT(initialized_);
    return sse2_supported_;
  }
  static bool sse4_1_supported() {
    DEBUG_ASSERT(initialized_);
    return sse4_1_supported_ && FLAG_use_sse41 && !FLAG_target_unknown_cpu;
  }
  static bool popcnt_supported() {
    DEBUG_ASSERT(initialized_);
    return popcnt_supported_ && !FLAG_target_unknown_cpu;
  }
  static bool abm_supported() {
    DEBUG_ASSERT(initialized_);
    return abm_supported_ && !FLAG_target_unknown_cpu;
  }
  // Raya (SP-034): what this host CPU and OS support, read with CPUID and
  // XGETBV, whatever --target-unknown-cpu says. AOT code uses them only
  // under --raya-simd-x64-native (the snapshot then needs a CPU like this
  // one); JIT code could use them directly.
  static bool raya_ssse3() { return raya_ssse3_; }
  static bool raya_sse41() { return raya_sse41_; }
  static bool raya_avx2() { return raya_avx2_; }
  static bool raya_avx512() { return raya_avx512_; }  // F + BW + VL
  static bool raya_avx512_vnni() { return raya_avx512_vnni_; }
  static bool raya_avx_vnni() { return raya_avx_vnni_; }
  // Raya (SP-040): FMA3, SSE4.2 and AVX-512 DQ.
  static bool raya_fma() { return raya_fma_; }
  static bool raya_sse42() { return raya_sse42_; }
  static bool raya_avx512dq() { return raya_avx512dq_; }

 private:
  static const char* hardware_;
  static bool sse2_supported_;
  static bool sse4_1_supported_;
  static bool popcnt_supported_;
  static bool abm_supported_;
  static bool raya_ssse3_;
  static bool raya_sse41_;
  static bool raya_avx2_;
  static bool raya_avx512_;
  static bool raya_avx512_vnni_;
  static bool raya_avx_vnni_;
  static bool raya_fma_;
  static bool raya_sse42_;
  static bool raya_avx512dq_;
  static void RayaProbe();
#if defined(DEBUG)
  static bool initialized_;
#endif
};

class TargetCPUFeatures : public AllStatic {
 public:
  static void Init() { HostCPUFeatures::Init(); }
  static void Cleanup() { HostCPUFeatures::Cleanup(); }
  static const char* hardware() { return HostCPUFeatures::hardware(); }
  static bool sse2_supported() { return HostCPUFeatures::sse2_supported(); }
  static bool sse4_1_supported() { return HostCPUFeatures::sse4_1_supported(); }
  static bool popcnt_supported() { return HostCPUFeatures::popcnt_supported(); }
  static bool abm_supported() { return HostCPUFeatures::abm_supported(); }
  static bool double_truncate_round_supported() {
    return HostCPUFeatures::sse4_1_supported();
  }
};

}  // namespace dart

#endif  // RUNTIME_VM_CPU_X64_H_
