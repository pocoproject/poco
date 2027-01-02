/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#ifndef QUILL_MODULE
  #include <cstdint>
#endif

#if defined(__ARM_ARCH) || defined(_M_ARM) || defined(_M_ARM64) || defined(__PPC64__) ||           \
  defined(__PPC__) || defined(__wasm__)
  // ARM, PowerPC or WebAssembly — use ChronoTimeUtils for timestamping
  #include "quill/core/ChronoTimeUtils.h"
  #if defined(_MSC_VER) && defined(_M_ARM64) && !defined(__aarch64__)
    // _ReadStatusReg and ARM64_SYSREG
    #include <intrin.h>
  #endif

#elif defined(__riscv) || defined(__s390x__) || defined(__loongarch64)
// RISC-V, IBM Z (s390x), or LoongArch — no special intrinsics required

#else
  // Assume x86 or x86-64 platform
  #if __has_include(<intrin.h>) && defined(_MSC_VER)
    // Use Windows-specific intrinsics
    #include <intrin.h>
  #elif __has_include(<x86gprintrin.h>) && !defined(__INTEL_COMPILER)
    // Use x86 general-purpose intrinsics if available and not using Intel compiler
    #include <x86gprintrin.h>
  #else
    // Fallback to standard x86 intrinsics
    #include <x86intrin.h>
  #endif

#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
#if defined(__aarch64__)
// arm64
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  // System timer of ARMv8 runs at a different frequency than the CPU's.
  // The frequency is fixed, typically in the range 1-50MHz.  It can be
  // read at CNTFRQ special register.  We assume the OS has set up the virtual timer properly.
  int64_t virtual_timer_value;
  __asm__ volatile("mrs %0, cntvct_el0" : "=r"(virtual_timer_value));
  return static_cast<uint64_t>(virtual_timer_value);
}
#elif defined(_MSC_VER) && defined(_M_ARM64)
// arm64 with MSVC, which has no GCC-style asm: the same CNTVCT_EL0 read through its intrinsic
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  return static_cast<uint64_t>(_ReadStatusReg(ARM64_SYSREG(3, 3, 14, 0, 2)));
}
#elif (defined(__ARM_ARCH) && !defined(_MSC_VER))
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  // 32-bit ARM: PMCCNTR is a 32-bit cycle counter that wraps within minutes and also assumes
  // the PMCR.D divider is set. After a wrap, RdtscClock computes a hugely negative difference
  // that never triggers a resync, producing timestamps far in the past. Use the steady clock
  // instead, which was already the fallback when user-mode PMU access was unavailable
  return detail::get_steady_time_ns();
}
#elif defined(__riscv) && (__riscv_xlen == 32)
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  // RV32 reads the 64-bit time counter in two halves. The high half is read again, and the read
  // repeated when the low half wrapped in between
  uint32_t high;
  uint32_t low;
  uint32_t high_again;

  do
  {
    __asm__ volatile("rdtimeh %0" : "=r"(high));
    __asm__ volatile("rdtime %0" : "=r"(low));
    __asm__ volatile("rdtimeh %0" : "=r"(high_again));
  } while (high != high_again);

  return (static_cast<uint64_t>(high) << 32) | low;
}
#elif defined(__riscv)
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  uint64_t tsc;
  __asm__ volatile("rdtime %0" : "=r"(tsc));
  return tsc;
}
#elif defined(__loongarch64)
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  uint64_t tsc;
  __asm__ volatile("rdtime.d %0,$r0" : "=r"(tsc));
  return tsc;
}
#elif defined(__s390x__)
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  uint64_t tsc;
  __asm__ volatile("stck %0" : "=Q"(tsc) : : "cc");
  return tsc;
}
#elif (defined(_M_ARM) || defined(__PPC64__) || defined(__PPC__) || defined(__wasm__))
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept
{
  // soft failover
  return detail::get_steady_time_ns();
}
#else
// This branch requires x86. Other supported architectures have an explicit branch above.
/**
 * Get the TSC counter
 * @return rdtsc timestamp
 */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept { return __rdtsc(); }
#endif

} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * Reads the counter of ClockSource::tsc(), e.g. in UserClockSource::now() for a clock that returns
 * TimestampType::TscTicks. Backend::convert_rdtsc_to_epoch_time() converts the value to
 * nanoseconds since the Unix epoch.
 */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t rdtsc() noexcept { return detail::rdtsc(); }

QUILL_END_EXPORT

QUILL_END_NAMESPACE
