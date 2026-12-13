//    Copyright 2019-2025 namazso <admin@namazso.eu>
//    This file is part of OpenHashTab.
//
//    OpenHashTab is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    OpenHashTab is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.
#include "HashAlgorithm.h"

// Hashers.cpp is built once per target ISA level, exporting that level's HashAlgorithm table.

#if defined(_M_IX86)

extern "C" const HashAlgorithm* get_algorithms_x86();

static const HashAlgorithm* GetAlgorithmsForCpu() {
  return get_algorithms_x86();
}

#elif defined(_M_X64)

#include <bit>
#include <immintrin.h>
#include <intrin.h>

extern "C" const HashAlgorithm* get_algorithms_v1();
extern "C" const HashAlgorithm* get_algorithms_v2();
extern "C" const HashAlgorithm* get_algorithms_v3();
extern "C" const HashAlgorithm* get_algorithms_v4();

enum : uint32_t {
  SSE3_CPUID_MASK = 1u << 0,
  SSSE3_CPUID_MASK = 1u << 9,
  FMA_CPUID_MASK = 1u << 12,
  CMPXCHG16B_CPUID_MASK = 1u << 13,
  SSE41_CPUID_MASK = 1u << 19,
  SSE42_CPUID_MASK = 1u << 20,
  MOVBE_CPUID_MASK = 1u << 22,
  POPCNT_CPUID_MASK = 1u << 23,
  OSXSAVE_CPUID_MASK = (1u << 26) | (1u << 27),
  AVX_CPUID_MASK = 1u << 28,
  F16C_CPUID_MASK = 1u << 29,
  LAHF_CPUID_MASK = 1u << 0,
  LZCNT_CPUID_MASK = 1u << 5,
  BMI1_CPUID_MASK = 1u << 3,
  AVX2_CPUID_MASK = 1u << 5,
  BMI2_CPUID_MASK = 1u << 8,
  AVX512F_CPUID_MASK = 1u << 16,
  AVX512DQ_CPUID_MASK = 1u << 17,
  AVX512CD_CPUID_MASK = 1u << 28,
  AVX512BW_CPUID_MASK = 1u << 30,
  AVX512VL_CPUID_MASK = 1u << 31,

  V2_LEAF1_ECX_MASK = SSE3_CPUID_MASK | SSSE3_CPUID_MASK | CMPXCHG16B_CPUID_MASK | SSE41_CPUID_MASK | SSE42_CPUID_MASK | POPCNT_CPUID_MASK,
  V2_EXTENDED_LEAF1_ECX_MASK = LAHF_CPUID_MASK,
  V3_LEAF1_ECX_MASK = FMA_CPUID_MASK | MOVBE_CPUID_MASK | OSXSAVE_CPUID_MASK | AVX_CPUID_MASK | F16C_CPUID_MASK,
  V3_EXTENDED_LEAF1_ECX_MASK = LZCNT_CPUID_MASK,
  V3_LEAF7_EBX_MASK = BMI1_CPUID_MASK | AVX2_CPUID_MASK | BMI2_CPUID_MASK,
  V4_LEAF7_EBX_MASK = AVX512F_CPUID_MASK | AVX512DQ_CPUID_MASK | AVX512CD_CPUID_MASK | AVX512BW_CPUID_MASK | AVX512VL_CPUID_MASK,

  AVX_XGETBV_MASK = (1u << 2) | (1u << 1),
  AVX512_XGETBV_MASK = (7u << 5) | (1u << 2) | (1u << 1)
};

struct CpuidLeaf {
  uint32_t eax, ebx, ecx, edx;
};

static CpuidLeaf Cpuid(uint32_t leaf) {
  int regs[4];
  __cpuidex(regs, (int)leaf, 0);
  return std::bit_cast<CpuidLeaf>(regs);
}

static bool HasAll(uint32_t value, uint32_t mask) {
  return (value & mask) == mask;
}

// Detects x86-64 microarchitecture level (v1-v4) via CPUID and OS XCR0 support.
static unsigned GetMicroarchitectureLevel() {
  const auto max_leaf = Cpuid(0).eax;
  const auto max_extended_leaf = Cpuid(0x80000000).eax;
  if (max_leaf < 1 || max_extended_leaf < 0x80000001)
    return 1;

  const auto leaf1 = Cpuid(1);
  const auto extended_leaf1 = Cpuid(0x80000001);
  if (!HasAll(leaf1.ecx, V2_LEAF1_ECX_MASK) || !HasAll(extended_leaf1.ecx, V2_EXTENDED_LEAF1_ECX_MASK))
    return 1;

  if (max_leaf < 7 || !HasAll(leaf1.ecx, V3_LEAF1_ECX_MASK) || !HasAll(extended_leaf1.ecx, V3_EXTENDED_LEAF1_ECX_MASK))
    return 2;

  const auto xcr0 = _xgetbv(0);
  const auto leaf7 = Cpuid(7);
  if (!HasAll((uint32_t)xcr0, AVX_XGETBV_MASK) || !HasAll(leaf7.ebx, V3_LEAF7_EBX_MASK))
    return 2;

  if (!HasAll((uint32_t)xcr0, AVX512_XGETBV_MASK) || !HasAll(leaf7.ebx, V4_LEAF7_EBX_MASK))
    return 3;

  return 4;
}

static const HashAlgorithm* GetAlgorithmsForCpu() {
  switch (GetMicroarchitectureLevel()) {
  case 4:
    return get_algorithms_v4();
  case 3:
    return get_algorithms_v3();
  case 2:
    return get_algorithms_v2();
  default:
    return get_algorithms_v1();
  }
}

#elif defined(_M_ARM64)

extern "C" const HashAlgorithm* get_algorithms_arm64();

static const HashAlgorithm* GetAlgorithmsForCpu() {
  return get_algorithms_arm64();
}

#else
#error "Unsupported architecture"
#endif

std::span<const HashAlgorithm, HashAlgorithm::k_count> HashAlgorithm::All() {
  static const auto algorithms = GetAlgorithmsForCpu();
  return std::span<const HashAlgorithm, k_count>{algorithms, k_count};
}
