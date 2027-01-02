/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/QuillError.h"

#ifndef QUILL_MODULE
  #include <cerrno>
  #include <cstdint>
  #include <cstring>
  #include <string>
  #include <system_error>
  #include <utility>
  #include <vector>
#endif

#if defined(__CYGWIN__)
  #include <sched.h>
  #include <unistd.h>
#elif defined(_WIN32)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    // Mingw already defines this, so no need to redefine
    #define NOMINMAX
  #endif

  #include <windows.h>

  #include "quill/backend/Utf8Conv.h"
#elif defined(__APPLE__)
  #include <mach/mach_error.h>
  #include <mach/thread_act.h>
  #include <mach/thread_policy.h>
  #include <pthread.h>
  #include <unistd.h>
#elif defined(__FreeBSD__) || defined(__DragonFly__) || defined(__OpenBSD__)
  #include <pthread.h>
  #include <pthread_np.h>
  #include <sched.h>
  #include <unistd.h>
#else
  // linux, anything else
  #include <pthread.h>
  #include <sched.h>
  #include <unistd.h>
#endif

#if defined(_MSC_VER) && !defined(__clang__) && (defined(_M_X64) || defined(_M_IX86))
  #include <intrin.h>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * Hints the CPU that the thread is in a spin-wait loop. On x86 the pause instruction also stops
 * the loop from issuing loads faster than the memory subsystem can serve them
 */
QUILL_ATTRIBUTE_HOT inline void cpu_pause() noexcept
{
#if defined(_MSC_VER) && !defined(__clang__) && (defined(_M_X64) || defined(_M_IX86))
  _mm_pause();
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#elif (defined(__GNUC__) || defined(__clang__)) &&                                                 \
  (defined(__aarch64__) || (defined(__ARM_ARCH) && (__ARM_ARCH >= 7)))
  // ARMv6 and older have no yield instruction
  __asm__ __volatile__("yield");
#elif defined(_MSC_VER) && (defined(_M_ARM64) || defined(_M_ARM))
  YieldProcessor();
#endif
}

/**
 * Asks the CPU to start loading the cache line of `address`. It is only a hint: it does not
 * fault, and compiles to nothing where the compiler has no such instruction.
 */
inline void prefetch_cache_line(QUILL_MAYBE_UNUSED char const* address) noexcept
{
#if defined(__GNUC__) || defined(__clang__)
  __builtin_prefetch(address);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
  _mm_prefetch(address, _MM_HINT_T0);
#endif
}

/**
 * A record is normally ready when timestamp <= cutoff (wall time minus the grace period).
 * Otherwise, its first deferred check starts a steady-clock deadline one grace period ahead.
 * Either check can release it, so a backward clock change does not require waiting for wall
 * time to catch up. The deadline is kept across polls and cleared when the head advances.
 * @return {defer_timestamp, next_deadline}, with a zero deadline when the record can proceed.
 */
template <typename TSteadyNow>
QUILL_NODISCARD inline std::pair<bool, uint64_t> should_defer_timestamp(uint64_t timestamp, uint64_t cutoff,
                                                                        uint64_t grace_period_ns,
                                                                        uint64_t deadline, uint64_t steady_cutoff,
                                                                        TSteadyNow steady_now)
{
  if (timestamp <= cutoff)
  {
    // This record is already eligible. Clear any deadline from an earlier check.
    return {false, 0};
  }

  // Only a new deadline reads the current steady time. Rechecks use the scan's shared cutoff
  // so a pause between queues cannot release a newer head while an older one stays deferred.
  uint64_t const now = (deadline == 0) ? steady_now() : steady_cutoff;
  uint64_t const next_deadline = (deadline == 0) ? (now + grace_period_ns) : deadline;
  if (now < next_deadline)
  {
    // Keep this record queued and preserve its deadline for the next check.
    return {true, next_deadline};
  }

  // The grace window expired. Process this record and let the next queue head start a new window.
  return {false, 0};
}

// These helpers are used during backend worker setup and run on the backend worker thread.
// They are not part of the normal multi-threaded frontend logging hot path.
/***/
QUILL_ATTRIBUTE_COLD inline void set_cpu_affinity(QUILL_MAYBE_UNUSED std::vector<uint16_t> const& cpu_ids)
{
  if (cpu_ids.empty())
  {
    return;
  }

#if defined(__CYGWIN__)
  // setting cpu affinity on cygwin is not supported
#elif defined(_WIN32)
  // core number starts from 0
  // The mask addresses CPUs within the thread's processor group.
  DWORD_PTR mask = 0;
  constexpr uint32_t max_bits = sizeof(DWORD_PTR) * 8;

  for (uint16_t const cpu_id : cpu_ids)
  {
    if (cpu_id >= max_bits)
    {
      QUILL_THROW(QuillError{std::string{"Failed to set cpu affinity - invalid cpu id: "} + std::to_string(cpu_id)});
    }

    mask |= (static_cast<DWORD_PTR>(1) << cpu_id);
  }

  auto ret = SetThreadAffinityMask(GetCurrentThread(), mask);
  if (ret == 0)
  {
    auto const last_error = std::error_code(static_cast<int>(GetLastError()), std::system_category());

    QUILL_THROW(
      QuillError{std::string{"Failed to set cpu affinity - errno: " + std::to_string(last_error.value()) +
                             " error: " + last_error.message()}});
  }
#elif defined(__APPLE__)
  // I don't think that's possible to link a thread with a specific core with Mac OS X
  // This may be used to express affinity relationships  between threads in the task.
  // Threads with the same affinity tag will be scheduled to share an L2 cache if possible.
  // Only the first cpu_id is used because macOS does not provide a per-core affinity API.
  thread_affinity_policy_data_t policy = {cpu_ids.front()};

  // Get the mach thread bound to this thread
  thread_port_t mach_thread = pthread_mach_thread_np(pthread_self());

  auto const err =
    thread_policy_set(mach_thread, THREAD_AFFINITY_POLICY, reinterpret_cast<thread_policy_t>(&policy), 1);
  if (QUILL_UNLIKELY(err != KERN_SUCCESS))
  {
    QUILL_THROW(QuillError{std::string{"Failed to set cpu affinity - error: "} +
                           std::to_string(err) + " " + mach_error_string(err)});
  }
#else
  // POSIX platforms
  #if defined(__NetBSD__)
  cpuset_t* cpuset;
  cpuset = cpuset_create();
  if (cpuset == nullptr)
  {
    QUILL_THROW(QuillError{"Failed to create cpuset"});
  }
  cpuset_zero(cpuset);
  size_t const max_cpus = cpuset_size(cpuset) * 8u;
  for (uint16_t const cpu_id : cpu_ids)
  {
    if (cpu_id >= max_cpus)
    {
      cpuset_destroy(cpuset);
      QUILL_THROW(QuillError{std::string{"Failed to set cpu affinity - invalid cpu id: "} + std::to_string(cpu_id)});
    }

    cpuset_set(cpu_id, cpuset);
  }
  auto const err = pthread_setaffinity_np(pthread_self(), cpuset_size(cpuset), cpuset);
  cpuset_destroy(cpuset);
  #elif defined(__FreeBSD__)
  cpuset_t cpuset;
  CPU_ZERO(&cpuset);
  for (uint16_t const cpu_id : cpu_ids)
  {
    if (cpu_id >= CPU_SETSIZE)
    {
      QUILL_THROW(QuillError{std::string{"Failed to set cpu affinity - invalid cpu id: "} + std::to_string(cpu_id)});
    }

    CPU_SET(cpu_id, &cpuset);
  }
  auto const err = pthread_setaffinity_np(pthread_self(), sizeof(cpuset_t), &cpuset);
  #elif defined(__OpenBSD__) || defined(__EMSCRIPTEN__)
  // OpenBSD and WebAssembly don't support CPU affinity, so we'll use a placeholder
  auto const err = 0; // Assume success
  #else
  cpu_set_t cpuset;
  CPU_ZERO(&cpuset);
  for (uint16_t const cpu_id : cpu_ids)
  {
    if (cpu_id >= CPU_SETSIZE)
    {
      QUILL_THROW(QuillError{std::string{"Failed to set cpu affinity - invalid cpu id: "} + std::to_string(cpu_id)});
    }

    CPU_SET(cpu_id, &cpuset);
  }
  auto const err = sched_setaffinity(0, sizeof(cpuset), &cpuset);
  #endif

  #if defined(__FreeBSD__) || defined(__NetBSD__)
  if (QUILL_UNLIKELY(err != 0))
  {
    auto const error = std::error_code(err, std::generic_category());
    QUILL_THROW(QuillError{std::string{
      "Failed to set cpu affinity - error: " + std::to_string(error.value()) + " " + error.message()}});
  }
  #else
  if (QUILL_UNLIKELY(err == -1))
  {
    // glibc and musl use static messages for these errors.
    QUILL_THROW(QuillError{std::string{"Failed to set cpu affinity - errno: " + std::to_string(errno) +
                                       " error: " + std::strerror(errno)}});
  }
  #endif
#endif
}

/***/
QUILL_ATTRIBUTE_COLD inline void set_thread_name(char const* name)
{
#if defined(__CYGWIN__) || defined(QUILL_NO_THREAD_NAME_SUPPORT)
  // Disabled on Cygwin.
  (void)name;
#elif defined(_WIN32)
  // Windows Server 2016 and Windows 10 1607 have SetThreadDescription only in KernelBase.dll, and
  // earlier versions do not have it, so the thread keeps no name there
  typedef HRESULT(WINAPI * SetThreadDescriptionSignature)(HANDLE, PCWSTR);

  // KernelBase.dll is always loaded in every Windows process
  HMODULE const hinstLibrary = ::GetModuleHandleW(L"KernelBase.dll");

  if (!hinstLibrary)
  {
    return;
  }

  FARPROC const proc_address = GetProcAddress(hinstLibrary, "SetThreadDescription");

  if (!proc_address)
  {
    return;
  }

  SetThreadDescriptionSignature callable;
  std::memcpy(&callable, &proc_address, sizeof(proc_address));

  std::wstring const name_ws = utf8_decode(name);
  HRESULT const hr = callable(GetCurrentThread(), name_ws.data());

  if (FAILED(hr))
  {
    QUILL_THROW(QuillError{"Failed to set thread name"});
  }
#elif defined(__APPLE__)
  // macOS keeps 63 bytes of a thread name and rejects a longer one, where Linux and the BSDs are
  // given the first 15 bytes below
  char truncated_name[64];
  std::strncpy(truncated_name, name, 63);
  truncated_name[63] = '\0';

  auto const res = pthread_setname_np(truncated_name);
  if (res != 0)
  {
    QUILL_THROW(QuillError{std::string{"Failed to set thread name - error: " + std::to_string(res) +
                                       " error: " + std::strerror(res)}});
  }
#else
  // Linux
  char truncated_name[16];
  std::strncpy(truncated_name, name, 15);
  truncated_name[15] = '\0';

  #if defined(__EMSCRIPTEN__)
  // WebAssembly threads have no names
  #elif defined(__OpenBSD__) || defined(__FreeBSD__)
  pthread_set_name_np(pthread_self(), truncated_name);
  #elif defined(__NetBSD__)
  // NetBSD takes a printf format and its argument
  auto const res = pthread_setname_np(pthread_self(), "%s", truncated_name);

  if (res != 0)
  {
    QUILL_THROW(QuillError{std::string{"Failed to set thread name - error: " + std::to_string(res) +
                                       " error: " + std::strerror(res)}});
  }
  #else
  auto const res = pthread_setname_np(pthread_self(), truncated_name);

  if (res != 0)
  {
    // glibc and musl use static messages for these errors.
    QUILL_THROW(QuillError{std::string{"Failed to set thread name - error: " + std::to_string(res) +
                                       " error: " + std::strerror(res)}});
  }
  #endif
#endif
}

/***/
QUILL_NODISCARD QUILL_ATTRIBUTE_COLD inline uint32_t get_process_id() noexcept
{
#if defined(_WIN32) && !defined(__CYGWIN__)
  return static_cast<uint32_t>(GetCurrentProcessId());
#else
  return static_cast<uint32_t>(getpid());
#endif
}
} // namespace detail

QUILL_END_NAMESPACE
