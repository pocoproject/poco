/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#if defined(_WIN32)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    // Mingw already defines this, so no need to redefine
    #define NOMINMAX
  #endif

  #include <windows.h>
#elif defined(__ANDROID__)
// No lock support on Android (no /tmp)
#else
  #ifndef QUILL_MODULE
    #include <cerrno>
    #include <cstdint>
  #endif
  #include <fcntl.h>
  #include <sys/file.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

#include "quill/core/Attributes.h"
#include "quill/core/QuillError.h"
#include "quill/core/ThreadPrimitives.h"

#ifndef QUILL_MODULE
  #include <string>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * @brief Ensures that only one instance of the backend worker is active.
 *
 * This class provides a mechanism to prevent multiple instances of the backend worker
 * from running within the same process. This can occur due to inconsistent linkage
 * (e.g., mixing static and shared libraries), potentially leading to duplicate backend
 * worker threads and unexpected behavior.
 *
 * On Windows, it utilizes a named mutex. On POSIX systems (Linux, macOS), it uses
 * flock() on a lock file in /tmp. The kernel automatically releases the lock when the
 * process exits, even on kill -9, so no stale locks are left behind.
 *
 * Disabled on Android, which lacks /tmp.
 */
class BackendWorkerLock
{
public:
  /***/
  explicit BackendWorkerLock(std::string const& pid)
  {
    (void)pid; // GCC 8 does not accept QUILL_MAYBE_UNUSED on the parameter of a constructor

#if defined(_WIN32)
    std::string name = "Local\\QuillBackendLock" + pid;

    // The mutex detects a duplicate backend by name. No thread waits to acquire it.
    // Create a named mutex. If it already exists in this process, the flag ERROR_ALREADY_EXISTS is set.
    _handle = CreateMutexA(nullptr, TRUE, name.data());

    if (_handle == nullptr)
    {
      QUILL_THROW(QuillError{"Failed to create mutex '" + name + "'"});
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
      // Another instance in the same process already holds the lock.
      CloseHandle(_handle);
      _handle = nullptr;

      QUILL_THROW(QuillError{duplicate_backend_message});
    }
#elif defined(__ANDROID__)
    // disabled
#else
    std::string const path = lock_file_path(pid);

    // Open or create the lock file. The file itself is just a vessel for the kernel lock.
    // Retry only on EINTR. The lock is a diagnostic aid: if the file cannot be opened (read-only
    // or missing /tmp, a file owned by another user, a planted symlink) skip the check instead of
    // delaying startup with retries that cannot succeed.
    int fd{-1};
    do
    {
      // O_CLOEXEC prevents the flock from leaking into fork/exec'd children, which would keep
      // the lock alive after this process exits and falsely report a duplicate backend for an
      // unrelated process that recycles the pid. O_NOFOLLOW refuses to open the predictable
      // /tmp path through a symlink planted by another local user; the failure is then treated
      // like any other open failure below and the check is skipped
      fd = open(path.data(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    } while (fd == -1 && errno == EINTR);

    if (fd == -1)
    {
      return;
    }

    _fd = fd;
    _path = path;

    // Try to acquire an exclusive lock without blocking.
    // Each open() creates a separate file description, so two BackendWorkerLock instances
    // in the same process get independent locks. flock returns -1 with errno EWOULDBLOCK
    // if the lock is already held.
    // Retry on EINTR and transient errors, but EWOULDBLOCK means a genuine duplicate.
    constexpr int max_retries{3};
    constexpr uint64_t retry_delay_ns{100000000}; // 100 ms
    int flock_err{0};
    for (int attempt = 0; attempt < max_retries; ++attempt)
    {
      int ret{0};
      do
      {
        ret = flock(_fd, LOCK_EX | LOCK_NB);
      } while (ret != 0 && errno == EINTR);

      if (ret == 0)
      {
        flock_err = 0;
        break;
      }

      flock_err = errno;

      if (flock_err == EWOULDBLOCK)
      {
        // The lock is genuinely held by another instance — no point retrying.
        break;
      }

      if (attempt < max_retries - 1)
      {
        sleep_for_ns(retry_delay_ns);
      }
    }

    if (flock_err != 0)
    {
      close(_fd);
      _fd = -1;

      if (flock_err == EWOULDBLOCK)
      {
        QUILL_THROW(QuillError{duplicate_backend_message});
      }

      // For any other flock() error (e.g. EIO, ENOMEM, ENOLCK) that persists after
      // retries, the lock is only a diagnostic aid. Skip the check rather than
      // crashing the application.
    }
#endif
  }

  /***/
  ~BackendWorkerLock()
  {
#if defined(_WIN32)
    if (_handle != nullptr)
    {
      ReleaseMutex(_handle);
      CloseHandle(_handle);
      _handle = nullptr;
    }
#elif defined(__ANDROID__)
    // disabled
#else
    if (_fd != -1)
    {
      // Unlink while the lock is still held so the file is removed before anyone else
      // can acquire the same path. On kill -9 the kernel releases the flock but the
      // file remains on disk — harmless, /tmp is cleaned on reboot.
      // After fork() the child has a copy of this lock, and the file is still the one of the parent
      if (_pid == getpid())
      {
        unlink(_path.data());
      }

      // Closing the fd releases the flock automatically.
      close(_fd);
      _fd = -1;
    }
#endif
  }

  // Disable copy and assignment.
  BackendWorkerLock(BackendWorkerLock const&) = delete;
  BackendWorkerLock& operator=(BackendWorkerLock const&) = delete;

#if !defined(_WIN32) && !defined(__ANDROID__)
  /** @return the path of the lock file of a process, also for the tests */
  QUILL_NODISCARD static std::string lock_file_path(std::string const& pid)
  {
    std::string path = "/tmp/QuillBackendLock" + pid;

  #if defined(__linux__)
    // Containers that share /tmp can run processes with the same id, e.g. 1: a process id is
    // unique in its PID namespace only
    struct stat pid_namespace{};
    if (stat("/proc/self/ns/pid", &pid_namespace) == 0)
    {
      path += "_" + std::to_string(pid_namespace.st_ino);
    }
  #endif

    return path;
  }
#endif

private:
  static constexpr char const* duplicate_backend_message{
    "Duplicate backend worker thread detected. This indicates that the logging library has "
    "been compiled into multiple binary modules (for instance, one module using a static build "
    "and another using a shared build), resulting in separate instances of the backend worker. "
    "Please build and link the logging library uniformly as a shared library with exported "
    "symbols to ensure a single backend instance."};

#if defined(_WIN32)
  HANDLE _handle{nullptr};
#elif defined(__ANDROID__)
  // disabled
#else
  int _fd{-1};
  pid_t _pid{getpid()}; /**< The process that opened the file */
  std::string _path;
#endif
};
} // namespace detail

QUILL_END_NAMESPACE
