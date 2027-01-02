/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/BackendManager.h"
#include "quill/backend/BackendOptions.h" // IWYU pragma: export
#include "quill/backend/BackendWorker.h"
#include "quill/backend/ManualBackendWorker.h" // IWYU pragma: export
#include "quill/backend/SignalHandler.h"       // IWYU pragma: export
#include "quill/backend/SignalHandlerFlush.h"
#include "quill/backend/ThreadUtilities.h"
#include "quill/core/Attributes.h"
#include "quill/core/LoggerBase.h"
#include "quill/core/MetricManager.h"
#include "quill/core/QuillError.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <atomic>
  #include <csignal>
  #include <cstdint>
  #include <cstdlib>
  #include <mutex>
  #include <string>
  #include <vector>
#endif

#if !defined(_WIN32)
  #include <pthread.h>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/** Version Info, set by QUILL_VERSION_MAJOR, QUILL_VERSION_MINOR and QUILL_VERSION_PATCH in Attributes.h **/
inline constexpr uint32_t VersionMajor{QUILL_VERSION_MAJOR};
inline constexpr uint32_t VersionMinor{QUILL_VERSION_MINOR};
inline constexpr uint32_t VersionPatch{QUILL_VERSION_PATCH};
inline constexpr uint32_t Version{QUILL_VERSION};

class Backend
{
public:
  /**
   * Starts the backend thread. With BackendOptions::synchronous there is no thread, and the log
   * calls write their records themselves.
   * @param options Backend options to configure the backend behavior.
   * @note On POSIX the backend thread blocks BackendOptions::blocked_signals, by default every
   * signal except those that it causes itself, e.g. SIGSEGV or SIGPIPE, and SIGPROF. A signal sent
   * to the process, e.g. SIGTERM, then runs its handler on another thread, which can wait for the
   * backend thread, see flush_from_signal_handler().
   * @note A child process of fork() has the loggers and sinks of its parent but no backend thread,
   * and calls start() itself to log. While the backend runs, fork() waits until the records logged
   * so far are written, for 5 seconds at most, so that the child does not write them again.
   * A pthread_atfork() handler that logs must be registered after the first start().
   * @note Concurrent calls to start() and stop() from different threads are not supported.
   */
  QUILL_ATTRIBUTE_COLD static void start(BackendOptions const& options = BackendOptions{})
  {
    detail::BackendWorker::validate_options(options);

    detail::BackendManager::instance().start_once(
      [options]()
      {
        // Static-destruction ordering matters here because Backend::stop() runs via
        // std::atexit. Any singleton the backend may touch during shutdown must be
        // constructed before we register the atexit handler, otherwise it could be
        // destroyed first and the backend could dereference freed state while draining
        // queues.
        //
        // BackendManager construction already pins ThreadContextManager, SinkManager,
        // LoggerManager and SignalHandlerFlushContext because BackendWorker stores references to
        // them as members. SignalHandlerContext and MetricManager are not pinned that way, so
        // construct them explicitly before atexit registration.
        (void)detail::SignalHandlerContext::instance();
        (void)detail::MetricManager::instance();

        // Run the backend worker thread, we wait here until the thread enters the main loop
        detail::BackendManager::instance().start_backend_thread(options);

        // The handlers of init_signal_handler() on Windows also flush through this thread
        detail::SignalHandlerContext::instance().backend_thread_id.store(
          detail::BackendManager::instance().get_backend_thread_id());

        _register_process_handlers();
      });
  }

  /**
   * Starts the backend thread and initialises a signal handler.
   *
   * @param backend_options Backend options to configure the backend behavior.
   * @param signal_handler_options SignalHandler options to configure the signal handler behavior.
   *
   * @note On POSIX, the built-in handler replaces the process handlers for the listed signals. On a
   *       crash, e.g. SIGSEGV or SIGABRT, it runs the one it replaced after the flush. The backend
   *       thread blocks signals as with start(BackendOptions).
   * @note Concurrent calls to start() and stop() from different threads are not supported.
   *
   * @note The signal handler does not log on the thread that receives the signal. It asks the
   * backend thread to write the queued records, then the messages of the handler, and to flush the
   * sinks, and waits until it has. With BackendOptions::synchronous the handler does this itself.
   * A thread needs no preparation for it, such as logging once or calling Frontend::preallocate().
   * The built-in handler should still be treated as a best-effort crash-preservation facility
   * rather than a general async-signal-safe logging API.
   *
   * @note On Windows, Backend::start() installs structured exception and console control handlers
   *       and, of catchable_signals, only the handler of SIGABRT, which abort() raises, e.g. when
   *       an exception leaves a thread. Install other CRT handlers separately with
   *       init_signal_handler() on the application threads that need them. Keep them off the
   *       backend worker thread.
   */
  QUILL_ATTRIBUTE_COLD static void start(BackendOptions const& backend_options,
                                         SignalHandlerOptions const& signal_handler_options)
  {
    detail::BackendWorker::validate_options(backend_options);

    detail::BackendManager::instance().start_once(
      [backend_options, signal_handler_options]()
      {
        QUILL_TRY
        {
          // See Backend::start(BackendOptions) for the shutdown-order rationale.
          // BackendManager construction already pins ThreadContextManager, SinkManager,
          // LoggerManager and SignalHandlerFlushContext through BackendWorker member references.
          (void)detail::MetricManager::instance();

          // Set before installing the handlers, which read the timeout
          auto& signal_handler_context = detail::SignalHandlerContext::instance();
          signal_handler_context.signal_handler_timeout_seconds.store(signal_handler_options.timeout_seconds);

#if defined(_WIN32)
          detail::SignalHandlerFlushContext::instance().timeout_seconds.store(signal_handler_options.timeout_seconds);
          detail::init_exception_handler();

          // abort() raises a signal and no exception, so the exception filter does not see it
          std::vector<int> const& catchable_signals = signal_handler_options.catchable_signals;
          if (std::find(catchable_signals.begin(), catchable_signals.end(), SIGABRT) !=
              catchable_signals.end())
          {
            init_signal_handler({SIGABRT});
          }
#else
          detail::init_signal_handler(signal_handler_options.catchable_signals);
#endif

          // Run the backend worker thread, we wait here until the thread enters the main loop
          detail::BackendManager::instance().start_backend_thread(backend_options);

          // We need to update the signal handler with some backend thread details
          signal_handler_context.backend_thread_id.store(
            detail::BackendManager::instance().get_backend_thread_id());

          _register_process_handlers();
        }
#if !defined(QUILL_NO_EXCEPTIONS)
        QUILL_CATCH(...)
        {
  #if defined(_WIN32)
          detail::deinit_exception_handler();
  #endif
          detail::restore_signal_handlers();
          throw;
        }
#endif
      });
  }

  /**
   * Stops the backend thread.
   *
   * @note When the built-in signal handler is enabled, this reinstalls the handlers the
   * Quill-managed signals had before Backend::start(). On Windows the CRT keeps SIGSEGV, SIGILL
   * and SIGFPE handlers per thread, while Quill saves the handlers found by the first thread that
   * installed its own. This restores those saved handlers on the calling thread only.
   * @note Concurrent calls to start() and stop() from different threads are not supported.
   * @note This function must not be called from backend-thread callbacks because it joins the
   *       backend worker thread. With BackendOptions::synchronous it does nothing in a sink or in a
   *       signal handler that interrupts the thread that writes.
   */
  QUILL_ATTRIBUTE_COLD static void stop()
  {
    detail::BackendManager& backend_manager = detail::BackendManager::instance();
    backend_manager.finish_pending_fork();

    if (backend_manager._backend_worker.is_writing_on_calling_thread())
    {
      // E.g. a signal handler calls exit() during a log call, which then never goes on
      return;
    }

    // The id also covers the thread-local destructors that run when the backend thread finishes
    uint32_t const backend_thread_id = get_thread_id();
    if (QUILL_UNLIKELY(detail::LoggerBase::is_current_thread_backend_thread() ||
                       ((backend_thread_id != 0) && (backend_thread_id == detail::get_thread_id()))))
    {
      QUILL_THROW(QuillError{"Backend::stop() cannot be called from the backend worker thread"});
    }

    std::lock_guard<std::mutex> const stop_lock{backend_manager._stop_mutex};

    detail::SignalHandlerContext::instance().backend_thread_id.store(0);
    backend_manager.stop_backend_thread();
#if defined(_WIN32)
    if (auto const fn = detail::SignalHandlerContext::instance().exception_handler_deinit_callback)
    {
      fn();
    }
#endif
    detail::restore_signal_handlers();
  }

  /**
   * Asks the backend thread to write the records queued before this call and flush the sinks.
   * An application's own signal handler can use this to request the same flush as the built-in
   * handler, with or without its crash message.
   *
   * The caller waits without using its queue, even if the signal interrupted a log statement.
   * This is best effort and has no timeout, except on Windows with SignalHandlerOptions, where it
   * returns false after SignalHandlerOptions::timeout_seconds. The call can wait indefinitely if
   * the interrupted thread holds a lock that the backend needs, e.g. the lock of a stream that a
   * sink writes to. With BackendOptions::synchronous the sinks run in this call: if the program
   * goes on after the handler, they must not log in it.
   *
   * @param signal_number the signal that the handler received, to also write the crash message of
   * the built-in handler after the queued records: "Received signal: SIGSEGV (signum: 11)" and,
   * except for SIGINT and SIGTERM, "Program terminated unexpectedly due to signal: SIGSEGV
   * (signum: 11)", to the logger of BackendOptions::signal_handler_logger_name. 0, the default,
   * writes no message.
   * @return true when the backend has served the request. Returns false if the backend stops
   * before it serves the request, without a running backend, on the backend thread, with a
   * migratable ManualBackendWorker or, with BackendOptions::synchronous, on a thread that the
   * signal interrupted while it was writing a record.
   * @note An idle backend thread reads the request when its BackendOptions::sleep_duration ends.
   *       With a ManualBackendWorker the call waits for the next poll.
   * @note thread-safe
   */
  static bool flush_from_signal_handler(int32_t signal_number = 0) noexcept
  {
    uint32_t const thread_id = detail::get_thread_id();
    if (!_can_wait_for_backend_thread(thread_id))
    {
      return false;
    }

    if (signal_number == 0)
    {
      return detail::flush_through_backend();
    }

    return detail::flush_with_signal_message(signal_number, thread_id, true);
  }

#if defined(_WIN32)
  /**
   * Asks the backend thread to write the records queued before this call, then the messages of the
   * built-in exception filter, and to flush the sinks, and waits until it has. An application's own
   * unhandled exception filter can use this to do what the built-in one does, see
   * flush_from_signal_handler().
   * @param exception_code the code of the exception, `ExceptionRecord->ExceptionCode`, e.g.
   * EXCEPTION_ACCESS_VIOLATION, for the messages "Received exception: EXCEPTION_ACCESS_VIOLATION
   * (Code: 3221225477)" and "Program terminated unexpectedly due to exception:
   * EXCEPTION_ACCESS_VIOLATION (Code: 3221225477)"
   * @return see flush_from_signal_handler()
   * @note thread-safe
   */
  static bool flush_from_exception_filter(uint32_t exception_code) noexcept
  {
    uint32_t const thread_id = detail::get_thread_id();
    if (!_can_wait_for_backend_thread(thread_id))
    {
      return false;
    }

    return detail::flush_with_exception_message(exception_code, thread_id);
  }

  /**
   * Asks the backend thread to write the records queued before this call, then the message of the
   * built-in console control handler, "Program interrupted by Ctrl+C or Ctrl+Break signal", and to
   * flush the sinks, and waits until it has. An application's own console control handler can use
   * this to do what the built-in one does, see flush_from_signal_handler().
   * @return see flush_from_signal_handler()
   * @note thread-safe
   */
  static bool flush_from_console_handler() noexcept
  {
    uint32_t const thread_id = detail::get_thread_id();
    if (!_can_wait_for_backend_thread(thread_id))
    {
      return false;
    }

    return detail::flush_with_console_message(thread_id);
  }
#endif

  /**
   * Notifies the backend thread to wake up.
   * It is possible to use a long backend sleep_duration and then notify the backend to wake up
   * from any frontend thread.
   *
   * @note thread-safe
   */
  static void notify() noexcept { detail::BackendManager::instance().notify_backend_thread(); }

  /**
   * Checks if the backend thread of Backend::start() is running.
   * @return True from Backend::start() until Backend::stop() is called. Requests of flush_log()
   * are still processed while it is false: by the final drain of Backend::stop(), and by the polls
   * of a ManualBackendWorker, for which it is always false.
   */
  QUILL_NODISCARD static bool is_running() noexcept
  {
    return detail::BackendManager::instance().is_backend_thread_running();
  }

  /**
   * Retrieves the ID of the backend thread.
   * @note Returns zero with BackendOptions::synchronous, and when a `ManualBackendWorker` is
   * initialized with thread migration enabled, because there is no persistent backend thread.
   * @return The ID of the backend thread.
   */
  QUILL_NODISCARD static uint32_t get_thread_id() noexcept
  {
    uint32_t const backend_thread_id = detail::BackendManager::instance().get_backend_thread_id();
    return (backend_thread_id == detail::synchronous_backend_thread_id) ? 0 : backend_thread_id;
  }

  /**
   * Converts an rdtsc value to epoch time.
   * This function uses the same clock as the backend and can be called from any frontend thread.
   * It is useful with ClockSource::tsc() or a user clock returning TimestampType::TscTicks when
   * you want a timestamp synchronized with the log files generated by the backend.
   *
   * Alternatively, use BackendTscClock from quill/BackendTscClock.h.
   * @param rdtsc_value The RDTSC value to convert.
   * @return The epoch time corresponding to the RDTSC value. Zero after the backend has stopped and,
   * without BackendOptions::synchronous, before it has processed a record with ClockSource::tsc().
   * @throws QuillError if the backend TSC configuration is invalid.
   */
  QUILL_NODISCARD static uint64_t convert_rdtsc_to_epoch_time(uint64_t rdtsc_value)
  {
    return detail::BackendManager::instance().convert_rdtsc_to_epoch_time(rdtsc_value);
  }

  /**
   * This feature is designed for advanced users who need to run the backend worker on their own thread,
   * providing more flexibility at the cost of complexity and potential pitfalls.
   *
   * This approach is generally not recommended due to the potential for inefficiency and complexity
   * in managing the backend worker outside the provided mechanisms.
   *
   * Important notes:
   *   - It can drive the backend from a thread the application already has, even its only thread,
   *     by calling `poll_one()`. The frontend queues are designed for a producer and a consumer on
   *     different threads, so running both on one thread works but pays for synchronization it
   *     does not need. Prefer `Backend::start()` when it fits the threading model.
   *   - The thread running the `ManualBackendWorker` can log, but it must not use backend-waiting
   *     flush paths from that same thread. See `ManualBackendWorker` for the manual-backend
   *     threading contract.
   *   - By default, one thread must own the `ManualBackendWorker`, perform all polling, and call
   *     `shutdown()`. This is the usual and recommended mode.
   *   - `ManualBackendWorker::init()` can opt into thread migration for externally managed executors
   *     and task pools. In that mode, worker operations may run on different threads but must never
   *     overlap, and the caller must provide a happens-before relationship between successive calls.
   *     See `ManualBackendWorker` for the reduced backend-thread checks in that mode.
   *   - Call `ManualBackendWorker::shutdown()` explicitly after polling has finished. It drains the
   *     pending messages first unless `BackendOptions::wait_for_queues_to_empty_before_exit` is
   *     false. Do not rely on the `ManualBackendWorker` destructor for shutdown ordering.
   *   - The built-in signal handler is not set up with `ManualBackendWorker`. If signal handling is
   *     required, set up your own handler, which can call `flush_from_signal_handler()`, and block
   *     the signals sent to the process on the `ManualBackendWorker` thread, as the thread of
   *     `start()` does. Signal-handler logging and flushing are not supported when thread
   *     migration is enabled.
   *   - `cpu_affinity`, `thread_name` and `blocked_signals` are ignored, and `init()` forces
   *     `sleep_duration = 0`, `enable_yield_when_idle = false` and `spin_wait_duration = 0`, so
   *     polling never sleeps, yields or waits on the calling thread.
   *   - Avoid performing very heavy tasks in your custom thread. Significant delays in calling `poll()`
   *     can lead to the SPSC queues of the frontend threads becoming full. When this happens, the
   *     frontend threads may need to allocate additional memory on the hot path.
   *
   * @code
   * std::thread backend_worker([]()
   *   {
   *     quill::ManualBackendWorker* manual_backend_worker = quill::Backend::acquire_manual_backend_worker();
   *
   *     quill::BackendOptions backend_options;
   *     manual_backend_worker->init(backend_options);
   *
   *     while (running)
   *     {
   *       manual_backend_worker->poll();
   *     }
   *
   *     manual_backend_worker->shutdown();
   *   });
   * @endcode
   */
  QUILL_ATTRIBUTE_COLD static ManualBackendWorker* acquire_manual_backend_worker()
  {
    ManualBackendWorker* manual_backend_worker{nullptr};

    // If a caller forgets to perform explicit ManualBackendWorker::shutdown(), the
    // ManualBackendWorker destructor can still drain queued metric events during static
    // destruction. Construct MetricManager before BackendManager so MetricMetadata stays alive
    // for that fallback drain path.
    (void)detail::MetricManager::instance();

    detail::BackendManager::instance().start_once(
      [&manual_backend_worker]() mutable
      { manual_backend_worker = detail::BackendManager::instance().get_manual_backend_worker(); },
      detail::BackendManager::Mode::Manual);

    if (!manual_backend_worker)
    {
      QUILL_THROW(
        QuillError{"acquire_manual_backend_worker() can only be called once per process. "
                   "Additionally, it should not be "
                   "called when start() has already been invoked"});
    }

    return manual_backend_worker;
  }

private:
  /** Registers the handlers for the exit of the process and for fork(), at the first start */
  QUILL_ATTRIBUTE_COLD static void _register_process_handlers()
  {
    if (detail::BackendManager::instance().is_atexit_registered())
    {
      return;
    }

    detail::BackendManager::instance().set_atexit_registered();

    // Set up an exit handler to call stop when the main application exits.
    // always call stop on destruction to log everything. std::atexit seems to be
    // working better with dll on windows compared to using ~LogManagerSingleton().
    std::atexit([]() { Backend::stop(); });

#if !defined(_WIN32)
    pthread_atfork([]() { detail::BackendManager::instance().prepare_fork(); },
                   []() { detail::BackendManager::instance().finish_fork(false); },
                   []()
                   {
                     // A thread that was in the signal handler, or that has to raise a signal
                     // again, is not in the child process
                     detail::SignalHandlerContext::instance().lock.store(0);
                     detail::SignalHandlerFlushContext::instance().deferred_signal.store(0);
                     detail::BackendManager::instance().finish_fork(true);
                   });
#endif
  }

  /** @return true if the thread `thread_id` can wait for a running backend thread to flush */
  QUILL_NODISCARD static bool _can_wait_for_backend_thread(uint32_t thread_id) noexcept
  {
    return detail::LoggerBase::is_backend_running() &&
      detail::can_wait_for_backend_thread(thread_id, detail::BackendManager::instance().get_backend_thread_id());
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
