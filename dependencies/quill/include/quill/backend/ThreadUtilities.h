/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/ThreadContextManager.h"

// Defines the other frontend functions that quill/core leaves to the backend. A program that logs
// links get_thread_name() from a file with this header, so it finds them there too
#include "quill/backend/FrontendDefinitions.h" // IWYU pragma: keep

#ifndef QUILL_MODULE
  #include <atomic>
  #include <cstdint>
  #include <cstring>
  #include <memory>
  #include <string>
  #include <string_view>
#endif

#if defined(_WIN32)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    // Mingw already defines this, so no need to redefine
    #define NOMINMAX
  #endif

  #include <windows.h>

#elif defined(__APPLE__)
  #include <mach/thread_act.h>
  #include <mach/thread_policy.h>
  #include <pthread.h>
#elif defined(__NetBSD__)
  #include <lwp.h>
  #include <pthread.h>
  #include <unistd.h>
#elif defined(__FreeBSD__)
  #include <pthread.h>
  #include <pthread_np.h>
  #include <sys/thr.h>
  #include <unistd.h>
#elif defined(__DragonFly__)
  #include <pthread.h>
  #include <pthread_np.h>
  #include <sys/lwp.h>
  #include <unistd.h>
#elif defined(__OpenBSD__)
  #include <pthread.h>
  #include <pthread_np.h>
  #include <unistd.h>
#elif defined(__CYGWIN__)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    #define NOMINMAX
  #endif

  #include <pthread.h>
  #include <unistd.h>
  #include <windows.h>
#else
  // linux
  #include <pthread.h>
  #include <sys/syscall.h>
  #include <unistd.h>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
#if defined(_WIN32)

/**
 * wstring to string
 * @param wstr input wide string
 * @return the value of input wide string as string
 */
QUILL_NODISCARD inline std::string ws2s(std::wstring_view wstr)
{
  if (wstr.empty())
  {
    return std::string{};
  }

  // Thread descriptions fit in the int length used by the Windows conversion.
  int const size_needed = ::WideCharToMultiByte(
    CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);

  if (size_needed == 0)
  {
    return std::string{};
  }

  std::string ret_val(static_cast<size_t>(size_needed), 0);
  ::WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), &ret_val[0],
                        size_needed, nullptr, nullptr);
  return ret_val;
}
#endif

/**
 * Returns the name of the thread. By default, each thread is unnamed.
 * If set_thread_name has not been used to set the name of the specified thread,
 * a null string is retrieved into name.
 * @return the thread name
 */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED inline std::string get_thread_name()
{
#if defined(__CYGWIN__) || defined(__ANDROID__) || defined(QUILL_NO_THREAD_NAME_SUPPORT)
  // Disabled on Cygwin and Android.
  return std::string{"ThreadNameDisabled"};
#elif defined(_WIN32)
  PWSTR data = nullptr;
  typedef HRESULT(WINAPI * GetThreadDescriptionSignature)(HANDLE, PWSTR*);

  // KernelBase.dll is always loaded in every Windows process
  HMODULE const hinstLibrary = ::GetModuleHandleW(L"KernelBase.dll");

  if (!hinstLibrary)
  {
    return std::string{"ThreadNameDisabled"};
  }

  FARPROC const proc_address = GetProcAddress(hinstLibrary, "GetThreadDescription");

  if (!proc_address)
  {
    return std::string{"ThreadNameDisabled"};
  }

  GetThreadDescriptionSignature callable;
  std::memcpy(&callable, &proc_address, sizeof(proc_address));

  HRESULT const hr = callable(GetCurrentThread(), &data);

  if (FAILED(hr) || QUILL_UNLIKELY(data == nullptr))
  {
    return std::string{"ThreadNameDisabled"};
  }

  std::unique_ptr<wchar_t, decltype(&::LocalFree)> const wide_name{data, &::LocalFree};
  return ws2s(wide_name.get());
#else
  // Apple, linux
  // Linux limits thread names to 15 characters, but macOS keeps up to 63 bytes, so size the
  // buffer for the longest name instead of truncating it
  char thread_name[64] = {'\0'};
  #if defined(__EMSCRIPTEN__)
  // WebAssembly threads have no names
  #elif defined(__OpenBSD__) || defined(__FreeBSD__)
  pthread_get_name_np(pthread_self(), &thread_name[0], sizeof(thread_name));
  #else
  auto res = pthread_getname_np(pthread_self(), &thread_name[0], sizeof(thread_name));
  if (res != 0)
  {
    // This runs on each thread's first log statement, and glibc reads the name from procfs;
    // degrade gracefully like the Windows branch instead of failing the log statement in
    // /proc-less environments (minimal containers, chroots)
    return std::string{"ThreadNameDisabled"};
  }
  #endif
  return std::string{thread_name};
#endif
}

#if defined(QUILL_USE_SEQUENTIAL_THREAD_ID) && !defined(QUILL_MODULE)
// Defined by QUILL_DEFINE_SEQUENTIAL_THREAD_ID, e.g. in an executable whose shared libraries use them
extern QUILL_VISIBILITY_DEFAULT std::atomic<uint32_t> g_next_thread_id;
extern QUILL_VISIBILITY_DEFAULT QUILL_THREAD_LOCAL uint32_t g_cached_thread_id;
#endif

/**
 * @return the thread ID of the calling thread
 */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED inline uint32_t get_thread_id() noexcept
{
#if defined(QUILL_USE_SEQUENTIAL_THREAD_ID)
  #if defined(QUILL_MODULE)
  // These statics inherit the exported function's visibility. On Linux, a startup-linked shared
  // library can resolve both to the executable's definitions even with -fvisibility=hidden.
  static std::atomic<uint32_t> g_next_thread_id{0};
  static QUILL_THREAD_LOCAL uint32_t g_cached_thread_id{0};
  #endif

  if (QUILL_LIKELY(g_cached_thread_id != 0u))
  {
    return g_cached_thread_id;
  }

  g_cached_thread_id = g_next_thread_id.fetch_add(1u, std::memory_order_relaxed) + 1u;
  return g_cached_thread_id;
#elif defined(_WIN32) || defined(__CYGWIN__)
  return static_cast<uint32_t>(GetCurrentThreadId());
#elif defined(__linux__)
  return static_cast<uint32_t>(::syscall(SYS_gettid));
#elif defined(__APPLE__)
  uint64_t tid64;
  // A null thread argument queries the current thread, which is always valid.
  pthread_threadid_np(nullptr, &tid64);
  return static_cast<uint32_t>(tid64);
#elif defined(__NetBSD__)
  return static_cast<uint32_t>(_lwp_self());
#elif defined(__FreeBSD__)
  long lwpid;
  // thr_self queries the caller and writes to a valid local address.
  thr_self(&lwpid);
  return static_cast<uint32_t>(lwpid);
#elif defined(__DragonFly__)
  return static_cast<uint32_t>(lwp_gettid());
#elif defined(__OpenBSD__)
  return static_cast<uint32_t>(getthrid());
#else
  return reinterpret_cast<uintptr_t>(pthread_self()); // (Ab)use pthread_self as a last resort option
#endif
}

} // namespace detail

QUILL_END_NAMESPACE
