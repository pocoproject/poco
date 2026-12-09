/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/BackendManager.h"
#include "quill/backend/BackendOptions.h"
#include "quill/backend/SignalHandler.h"
#include "quill/core/Attributes.h"
#include "quill/core/MetricManager.h"
#include "quill/core/QuillError.h"
#include "quill/core/ThreadContextManager.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <csignal>
  #include <cstdint>
  #include <cstdlib>
  #include <mutex>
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
   * Starts the backend thread.
   * @param options Backend options to configure the backend behavior.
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
        // BackendManager construction already pins ThreadContextManager,
        // SinkManager, and LoggerManager because BackendWorker stores references to
        // them as members. SignalHandlerContext and MetricManager are not pinned that
        // way, so construct them explicitly before atexit registration.
        (void)detail::SignalHandlerContext::instance();
        (void)detail::MetricManager::instance();

        // Run the backend worker thread, we wait here until the thread enters the main loop
        detail::BackendManager::instance().start_backend_thread(options);

        // Set up an exit handler to call stop when the main application exits.
        // always call stop on destruction to log everything. std::atexit seems to be
        // working better with dll on windows compared to using ~LogManagerSingleton().
        if (!detail::BackendManager::instance().is_atexit_registered())
        {
          detail::BackendManager::instance().set_atexit_registered();
          std::atexit([]() { Backend::stop(); });
        }
      });
  }

  /**
   * Starts the backend thread and initialises a signal handler.
   *
   * @param backend_options Backend options to configure the backend behavior.
   * @param signal_handler_options SignalHandler options to configure the signal handler behavior.
   *
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions the application's
   *         loggers use. The signal handler logs with TFrontendOptions.
   *
   * @note Enabling the built-in signal handler overrides the listed process signal handlers.
   * @note Concurrent calls to start() and stop() from different threads are not supported.
   *
   * @note When using the SignalHandler on Linux/MacOS, ensure that each spawned thread in your
   * application has performed one of the following actions:
   * i) Logged at least once.
   * or ii) Called Frontend::preallocate().
   * or iii) Blocked signals on that thread to prevent the signal handler from running on it.
   * This requirement is because the built-in signal handler utilizes the frontend queue state to
   * issue log statements and wait for flushing. The queue is constructed on its first use with
   * `new()`. Failing to meet any of the above criteria means the queue may be first-constructed
   * inside the signal handler, which is not signal-safe. Preallocating or logging once on those
   * threads avoids that first-use allocation, but the built-in handler should still be treated as a
   * best-effort crash-preservation facility rather than a general async-signal-safe logging API.
   *
   * @note On Windows, Backend::start() installs structured exception and console control handlers.
   *       CRT signal handlers are thread-specific and must be installed explicitly with
   *       init_signal_handler<TFrontendOptions>() on each frontend/user thread that needs them,
   *       not on the backend worker thread.
   */
  template <typename TFrontendOptions>
  QUILL_ATTRIBUTE_COLD static void start(BackendOptions const& backend_options,
                                         SignalHandlerOptions const& signal_handler_options)
  {
    detail::BackendWorker::validate_options(backend_options);

    // The signal handler logs through LoggerImpl<TFrontendOptions>, which must be the type of the
    // application's loggers
    detail::check_frontend_options(detail::FrontendOptionsValues::of<TFrontendOptions>());

    detail::BackendManager::instance().start_once(
      [backend_options, signal_handler_options]()
      {
        // These flags are only read in the catch block; unused in no-exception builds.
        QUILL_MAYBE_UNUSED bool signal_handler_initialized{false};
#if defined(_WIN32)
        QUILL_MAYBE_UNUSED bool exception_handler_initialized{false};
#else
        sigset_t set, oldset;
        QUILL_MAYBE_UNUSED bool signal_mask_modified{false};
#endif
        QUILL_TRY
        {
          // See Backend::start(BackendOptions) for the shutdown-order rationale.
          // BackendManager construction already pins ThreadContextManager,
          // SinkManager, and LoggerManager through BackendWorker member references.
          (void)detail::MetricManager::instance();

          // Set before installing the handlers, which read the timeout
          auto& signal_handler_context = detail::SignalHandlerContext::instance();
          signal_handler_context.logger_name = signal_handler_options.logger_name;
          signal_handler_context.excluded_logger_substrings = signal_handler_options.excluded_logger_substrings;
          signal_handler_context.signal_handler_timeout_seconds.store(signal_handler_options.timeout_seconds);

#if defined(_WIN32)
          detail::init_exception_handler<TFrontendOptions>();
          exception_handler_initialized = true;
#else
          // We do not want the signal handler to run in the backend worker thread.
          // Block signals in the caller thread so the backend worker inherits that mask.
          sigfillset(&set);
          if (sigprocmask(SIG_SETMASK, &set, &oldset) != 0)
          {
            QUILL_THROW(QuillError{"Failed to block signals before starting the backend thread"});
          }
          signal_mask_modified = true;
          detail::init_signal_handler<TFrontendOptions>(signal_handler_options.catchable_signals);
          signal_handler_initialized = true;
#endif

          // Run the backend worker thread, we wait here until the thread enters the main loop
          detail::BackendManager::instance().start_backend_thread(backend_options);

          // We need to update the signal handler with some backend thread details
          signal_handler_context.backend_thread_id.store(
            detail::BackendManager::instance().get_backend_thread_id());

#if defined(_WIN32)
        // nothing to do
#else
          // Unblock signals in the caller thread so subsequent threads do not inherit the blocked mask
          if (sigprocmask(SIG_SETMASK, &oldset, nullptr) != 0)
          {
            QUILL_THROW(
              QuillError{"Failed to restore the caller signal mask after backend startup"});
          }
          signal_mask_modified = false;
#endif

          // Set up an exit handler to call stop when the main application exits.
          // always call stop on destruction to log everything. std::atexit seems to be
          // working better with dll on windows compared to using ~LogManagerSingleton().
          if (!detail::BackendManager::instance().is_atexit_registered())
          {
            detail::BackendManager::instance().set_atexit_registered();
            std::atexit([]() { Backend::stop(); });
          }
        }
#if !defined(QUILL_NO_EXCEPTIONS)
        QUILL_CATCH(...)
        {
          if (signal_handler_initialized)
          {
            detail::restore_signal_handlers();
          }
  #if defined(_WIN32)
          if (exception_handler_initialized)
          {
            detail::deinit_exception_handler<TFrontendOptions>();
          }
  #else
          if (signal_mask_modified)
          {
            sigprocmask(SIG_SETMASK, &oldset, nullptr);
          }
  #endif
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
   *       backend worker thread.
   * @note thread-safe
   */
  QUILL_ATTRIBUTE_COLD static void stop()
  {
    detail::BackendManager& backend_manager = detail::BackendManager::instance();
    uint32_t const backend_thread_id = backend_manager.get_backend_thread_id();
    if (QUILL_UNLIKELY((backend_thread_id != 0) && (backend_thread_id == detail::get_thread_id())))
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
   * @note Returns zero when a `ManualBackendWorker` is initialized with thread migration enabled,
   * because there is no persistent backend thread in that mode.
   * @return The ID of the backend thread.
   */
  QUILL_NODISCARD static uint32_t get_thread_id() noexcept
  {
    return detail::BackendManager::instance().get_backend_thread_id();
  }

  /**
   * Converts an rdtsc value to epoch time.
   * This function uses the same clock as the backend and can be called from any frontend thread.
   * It is useful with ClockSource::tsc() or a user clock returning TimestampType::TscTicks when
   * you want a timestamp synchronized with the log files generated by the backend.
   *
   * Alternatively, use BackendTscClock from quill/BackendTscClock.h.
   * @param rdtsc_value The RDTSC value to convert.
   * @return The epoch time corresponding to the RDTSC value.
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
   *     required, you must manually set up the signal handler and block signals from reaching the `ManualBackendWorker` thread.
   *     See the `start<FrontendOptions>(BackendOptions, SignalHandlerOptions)` implementation for guidance on how to do this.
   *     Signal-handler logging and flushing are not supported when thread migration is enabled.
   *   - `cpu_affinity` and `thread_name` are ignored, and `init()` forces `sleep_duration = 0`,
   *     `enable_yield_when_idle = false` and `spin_wait_duration = 0`, so polling never sleeps,
   *     yields or waits on the calling thread.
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
      { manual_backend_worker = detail::BackendManager::instance().get_manual_backend_worker(); });

    if (!manual_backend_worker)
    {
      QUILL_THROW(
        QuillError{"acquire_manual_backend_worker() can only be called once per process. "
                   "Additionally, it should not be "
                   "called when start() has already been invoked"});
    }

    return manual_backend_worker;
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
