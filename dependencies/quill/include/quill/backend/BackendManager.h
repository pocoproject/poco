/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/BackendOptions.h"
#include "quill/backend/BackendUtilities.h"
#include "quill/backend/BackendWorker.h"
#include "quill/backend/FrontendDefinitions.h"
#include "quill/backend/ManualBackendWorker.h"
#include "quill/core/Attributes.h"
#include "quill/core/LoggerBase.h"
#include "quill/core/ThreadContextManager.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <cstdint>
  #include <mutex>
  #include <thread>
#endif

#if !defined(_WIN32)
  #include <signal.h>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

// Forward declarations
class Backend;
class BackendTscClock;

QUILL_END_EXPORT

namespace detail
{

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(push)
  #pragma warning(disable : 4324)
#endif

/**
 * Provides access to common collection class that are used by both the frontend and the backend
 * components of the logging system
 * There should only be only active instance of this class which is achieved by the
 * LogSystemManagerSingleton
 */
class BackendManager
{
public:
  /***/
  QUILL_EXPORT static inline BackendManager& instance() noexcept
  {
    static BackendManager instance;
    return instance;
  }

  /***/
  BackendManager(BackendManager const&) = delete;
  BackendManager& operator=(BackendManager const&) = delete;

private:
  friend class quill::Backend;
  friend class quill::BackendTscClock;

  /***/
  BackendManager() = default;
  ~BackendManager() = default;

  /***/
  QUILL_ATTRIBUTE_COLD void start_backend_thread(BackendOptions const& options)
  {
    // Start the backend worker
    _backend_worker.run(options, &_run_on_calling_thread);
  }

  /** How the backend was started. A manual worker stays claimed: stop() does not release it */
  enum class Mode : uint8_t
  {
    Stopped,
    Automatic,
    Manual
  };

  /**
   * Calls `start` unless the backend was started: automatically and not stopped since, or with
   * the manual worker. The backend is not started when `start` throws, and callers that arrive
   * meanwhile wait for it to return.
   */
  template <typename TStart>
  QUILL_ATTRIBUTE_COLD void start_once(TStart&& start, Mode mode = Mode::Automatic)
  {
    finish_pending_fork();

    // Called by a sink. fork() can hold the mutex while it waits for this thread
    if (LoggerBase::is_current_thread_backend_thread())
    {
      return;
    }

    std::lock_guard<std::mutex> const start_lock{_start_mutex};

    if (_mode == Mode::Stopped)
    {
      start();
      _mode = mode;

      // With BackendOptions::synchronous, writes what the threads logged before
      LoggerBase::run_synchronous_backend();
    }
  }

  /***/
  QUILL_ATTRIBUTE_COLD void stop_backend_thread() noexcept
  {
    _backend_worker.stop();

    std::lock_guard<std::mutex> const start_lock{_start_mutex};
    if (_mode == Mode::Automatic)
    {
      _mode = Mode::Stopped;
    }
  }

  /***/
  QUILL_NODISCARD uint32_t get_backend_thread_id() const noexcept
  {
    return _backend_worker.get_backend_thread_id();
  }

  /***/
  void notify_backend_thread() noexcept { _backend_worker.notify(); }

  /***/
  QUILL_NODISCARD bool is_backend_thread_running() const noexcept
  {
    return _backend_worker.is_running();
  }

  /***/
  QUILL_NODISCARD uint64_t convert_rdtsc_to_epoch_time(uint64_t rdtsc_value) const
  {
    return _backend_worker.time_since_epoch(rdtsc_value);
  }

  /***/
  QUILL_NODISCARD ManualBackendWorker* get_manual_backend_worker() noexcept
  {
    return &_manual_backend_worker;
  }

#if !defined(_WIN32)
  /**
   * Called in fork() before the process is copied, see BackendWorker::pause_for_fork(). Holds the
   * mutexes and blocks the signals of the calling thread until finish_fork()
   */
  QUILL_ATTRIBUTE_COLD void prepare_fork() noexcept
  {
    // The backend thread cannot wait for itself, e.g. when a sink starts a program
    if (LoggerBase::is_current_thread_backend_thread())
    {
      return;
    }

    // Also waits for a start(), a stop() or a fork() of another thread
    _stop_mutex.lock();
    _start_mutex.lock();

    // A signal handler could wait for the paused backend thread, see
    // Backend::flush_from_signal_handler()
    sigset_t all_signals;
    sigfillset(&all_signals);
    pthread_sigmask(SIG_SETMASK, &all_signals, &_signal_mask_before_fork);

    if (_backend_worker.is_running())
    {
      _backend_worker.pause_for_fork();
    }

    // Last, as a sink that runs on this thread in pause_for_fork() can call start()
    _thread_in_fork.store(std::this_thread::get_id());
    _parent_process_id = get_process_id();
  }

  /** Called in fork() after the process is copied, in the parent and in the child process */
  QUILL_ATTRIBUTE_COLD void finish_fork(bool is_child) noexcept
  {
    if (is_child)
    {
      // This thread destroys the static objects of the child, also when no backend was running
      exit_thread_id.store(std::this_thread::get_id(), std::memory_order_relaxed);
    }

    if (!is_thread_in_fork())
    {
      return;
    }

    _thread_in_fork.store(std::thread::id{});

    if (_backend_worker.is_running())
    {
      if (is_child)
      {
        _backend_worker.reset_in_forked_child();
        _mode = Mode::Stopped;
      }
      else
      {
        _backend_worker.resume_after_fork();
      }
    }

    // Read first, as another thread can fork once the mutexes are free. Restored last: a signal
    // that arrived meanwhile then runs its handler, which can use the backend
    sigset_t const signal_mask = _signal_mask_before_fork;
    _start_mutex.unlock();
    _stop_mutex.unlock();
    pthread_sigmask(SIG_SETMASK, &signal_mask, nullptr);
  }

  /** @return true from prepare_fork() to finish_fork(), also in the child process */
  QUILL_NODISCARD bool is_thread_in_fork() const noexcept
  {
    return _thread_in_fork.load() == std::this_thread::get_id();
  }
#endif

  /**
   * Called first by start() and stop(): a pthread_atfork() handler of the application can call
   * them in fork(), before finish_fork() has run
   */
  QUILL_ATTRIBUTE_COLD void finish_pending_fork() noexcept
  {
#if !defined(_WIN32)
    if (is_thread_in_fork())
    {
      finish_fork(get_process_id() != _parent_process_id);
    }
#endif
  }

private:
  /***/
  static void _run_on_calling_thread(bool is_retry)
  {
    instance()._backend_worker.run_on_calling_thread(is_retry);
  }

  /***/
  QUILL_NODISCARD bool is_atexit_registered() const noexcept { return _atexit_registered.load(); }

  /***/
  void set_atexit_registered() noexcept { _atexit_registered.store(true); }

private:
  // A std::mutex rather than the Spinlock used elsewhere: stop() holds it while joining the backend
  // thread, through the whole drain and final flush, so a concurrent caller should sleep instead of
  // spinning. Spinlock exists so the frontend headers avoid <mutex>; the backend already uses it.
  std::mutex _stop_mutex;
  std::mutex _start_mutex;
#if !defined(_WIN32)
  // Set by prepare_fork(). The std::thread::id of the thread stays the same in the child process
  std::atomic<std::thread::id> _thread_in_fork{std::thread::id{}};
  uint32_t _parent_process_id{0};      /**< Protected by the mutexes, as the next one */
  sigset_t _signal_mask_before_fork{}; /**< Of the thread in fork() */
#endif
  BackendWorker _backend_worker;
  ManualBackendWorker _manual_backend_worker{&_backend_worker};
  std::atomic<bool> _atexit_registered{false};
  Mode _mode{Mode::Stopped}; /**< Protected by _start_mutex */
};

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(pop)
#endif

} // namespace detail

QUILL_END_NAMESPACE
