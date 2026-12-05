// Copyright (c) 2012, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#include "vm/globals.h"
#if defined(TARGET_ARCH_X64)

#include "vm/cpu.h"
#include "vm/cpu_x64.h"

#include "vm/cpuinfo.h"

#if defined(DART_HOST_OS_WINDOWS) && defined(HOST_ARCH_X64)
#include <immintrin.h>  // _xgetbv
#include <intrin.h>     // __cpuidex
#endif

namespace dart {

DEFINE_FLAG(bool, use_sse41, true, "Use SSE 4.1 if available");

void CPU::FlushICache(uword start, uword size) {
  // Nothing to be done here.
}

const char* CPU::Id() {
  return
#if defined(DART_INCLUDE_SIMULATOR)
      "sim"
#endif  // !defined(DART_INCLUDE_SIMULATOR)
      "x64";
}

const char* HostCPUFeatures::hardware_ = nullptr;
bool HostCPUFeatures::sse2_supported_ = true;
bool HostCPUFeatures::sse4_1_supported_ = false;
bool HostCPUFeatures::popcnt_supported_ = false;
bool HostCPUFeatures::abm_supported_ = false;

bool HostCPUFeatures::raya_ssse3_ = false;
bool HostCPUFeatures::raya_sse41_ = false;
bool HostCPUFeatures::raya_avx2_ = false;
bool HostCPUFeatures::raya_avx512_ = false;
bool HostCPUFeatures::raya_avx512_vnni_ = false;
bool HostCPUFeatures::raya_avx_vnni_ = false;
bool HostCPUFeatures::raya_fma_ = false;
bool HostCPUFeatures::raya_sse42_ = false;
bool HostCPUFeatures::raya_avx512dq_ = false;

#if defined(DEBUG)
bool HostCPUFeatures::initialized_ = false;
#endif

// Raya (SP-034): CPUID leaves 1 and 7 (subleaves 0 and 1) and XCR0. AVX
// state needs XCR0 bits 1-2 (SSE, AVX); AVX-512 also bits 5-7 (opmask, the
// upper halves of ZMM0-15, ZMM16-31).
void HostCPUFeatures::RayaProbe() {
#if defined(HOST_ARCH_X64) && !defined(DART_INCLUDE_SIMULATOR)
  uint32_t r[4] = {0, 0, 0, 0};
  auto cpuid = [&](uint32_t leaf, uint32_t sub) {
#if defined(DART_HOST_OS_WINDOWS)
    int info[4];
    __cpuidex(info, static_cast<int>(leaf), static_cast<int>(sub));
    for (int i = 0; i < 4; i++) r[i] = static_cast<uint32_t>(info[i]);
#else
    __asm__ volatile("cpuid"
                     : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3])
                     : "a"(leaf), "c"(sub));
#endif
  };
  cpuid(0, 0);
  const uint32_t max_leaf = r[0];
  cpuid(1, 0);
  const uint32_t ecx1 = r[2];
  raya_ssse3_ = (ecx1 & (1u << 9)) != 0;
  raya_sse41_ = (ecx1 & (1u << 19)) != 0;
  const bool osxsave = (ecx1 & (1u << 27)) != 0;
  const bool avx = (ecx1 & (1u << 28)) != 0;
  uint64_t xcr0 = 0;
  if (osxsave) {
#if defined(DART_HOST_OS_WINDOWS)
    xcr0 = _xgetbv(0);
#else
    uint32_t lo = 0, hi = 0;
    __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
    xcr0 = (static_cast<uint64_t>(hi) << 32) | lo;
#endif
  }
  const bool os_avx = avx && (xcr0 & 0x6) == 0x6;
  const bool os_avx512 = os_avx && (xcr0 & 0xE0) == 0xE0;
  raya_sse42_ = (ecx1 & (1u << 20)) != 0;  // Raya (SP-040)
  raya_fma_ = os_avx && (ecx1 & (1u << 12)) != 0;
  if (max_leaf >= 7) {
    cpuid(7, 0);
    const uint32_t ebx7 = r[1], ecx7 = r[2], eax7 = r[0];
    raya_avx2_ = os_avx && (ebx7 & (1u << 5)) != 0;
    raya_avx512_ = os_avx512 && (ebx7 & (1u << 16)) != 0 &&
                   (ebx7 & (1u << 30)) != 0 && (ebx7 & (1u << 31)) != 0;
    raya_avx512_vnni_ = raya_avx512_ && (ecx7 & (1u << 11)) != 0;
    raya_avx512dq_ = raya_avx512_ && (ebx7 & (1u << 17)) != 0;  // SP-040
    if (eax7 >= 1) {
      cpuid(7, 1);
      raya_avx_vnni_ = os_avx && (r[0] & (1u << 4)) != 0;
    }
  }
#endif
}

#if !defined(DART_INCLUDE_SIMULATOR)
void HostCPUFeatures::Init() {
  CpuInfo::Init();
  hardware_ = CpuInfo::GetCpuModel();
  sse4_1_supported_ = CpuInfo::FieldContains(kCpuInfoFeatures, "sse4_1") ||
                      CpuInfo::FieldContains(kCpuInfoFeatures, "sse4.1");
  popcnt_supported_ = CpuInfo::FieldContains(kCpuInfoFeatures, "popcnt");
  abm_supported_ = CpuInfo::FieldContains(kCpuInfoFeatures, "abm");
  RayaProbe();  // Raya (SP-034)
#if defined(DEBUG)
  initialized_ = true;
#endif
}

void HostCPUFeatures::Cleanup() {
  DEBUG_ASSERT(initialized_);
#if defined(DEBUG)
  initialized_ = false;
#endif
  ASSERT(hardware_ != nullptr);
  free(const_cast<char*>(hardware_));
  hardware_ = nullptr;
  CpuInfo::Cleanup();
}

#else  // !defined(DART_INCLUDE_SIMULATOR)

void HostCPUFeatures::Init() {
  CpuInfo::Init();
  hardware_ = CpuInfo::GetCpuModel();
  sse4_1_supported_ = false;
  popcnt_supported_ = false;
  abm_supported_ = false;
#if defined(DEBUG)
  initialized_ = true;
#endif
}

void HostCPUFeatures::Cleanup() {
  DEBUG_ASSERT(initialized_);
#if defined(DEBUG)
  initialized_ = false;
#endif
  ASSERT(hardware_ != nullptr);
  free(const_cast<char*>(hardware_));
  hardware_ = nullptr;
  CpuInfo::Cleanup();
}
#endif  // !defined(DART_INCLUDE_SIMULATOR)

}  // namespace dart

#endif  // defined TARGET_ARCH_X64
