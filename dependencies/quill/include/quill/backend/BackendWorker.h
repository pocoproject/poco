/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#if defined(_WIN32)
  #include "quill/backend/Utf8Conv.h"
#endif

#include "quill/UserClockSource.h"
#include "quill/backend/BackendMdcState.h"
#include "quill/backend/BackendOptions.h"
#include "quill/backend/BackendUtilities.h"
#include "quill/backend/BackendWorkerLock.h"
#include "quill/backend/BacktraceStorage.h"
#include "quill/backend/NamedArgsFormat.h"
#include "quill/backend/NamedArgsTemplateCache.h"
#include "quill/backend/PatternFormatter.h"
#include "quill/backend/RdtscClock.h"
#include "quill/backend/ThreadUtilities.h"
#include "quill/backend/TransitEvent.h"
#include "quill/backend/TransitEventBuffer.h"

#include "quill/core/Attributes.h"
#include "quill/core/BoundedSPSCQueue.h"
#include "quill/core/BufferUtilities.h"
#include "quill/core/ChronoTimeUtils.h"
#include "quill/core/Codec.h"
#include "quill/core/Common.h"
#include "quill/core/DynamicFormatArgStore.h"
#include "quill/core/LogLevel.h"
#include "quill/core/LoggerBase.h"
#include "quill/core/LoggerManager.h"
#include "quill/core/MacroMetadata.h"
#include "quill/core/MathUtilities.h"
#include "quill/core/Metric.h"
#include "quill/core/MetricManager.h"
#include "quill/core/QuillError.h"
#include "quill/core/SinkManager.h"
#include "quill/core/ThreadContextManager.h"
#include "quill/core/ThreadPrimitives.h"
#include "quill/core/TimeUtilities.h"
#include "quill/core/UnboundedSPSCQueue.h"
#include "quill/sinks/Sink.h"

#include "quill/bundled/fmt/base.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <array>
  #include <atomic>
  #include <chrono>
  #include <condition_variable>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <ctime>
  #include <exception>
  #include <functional>
  #include <iterator>
  #include <limits>
  #include <memory>
  #include <mutex>
  #include <new>
  #include <optional>
  #include <string>
  #include <string_view>
  #include <thread>
  #include <unordered_map>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT
class ManualBackendWorker; // Forward declaration
QUILL_END_EXPORT

namespace detail
{

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(push)
  #pragma warning(disable : 4324)
#endif

class BackendWorker
{
public:
  /**
   * Constructor
   */
  BackendWorker() = default;

  /**
   * Deleted
   */
  BackendWorker(BackendWorker const&) = delete;
  BackendWorker& operator=(BackendWorker const&) = delete;

  /**
   * Destructor
   */
  ~BackendWorker()
  {
    // This destructor will run during static destruction as the thread is part of the singleton
    stop();
    _rdtsc_clock.store(nullptr, std::memory_order_release);
  }

  /***/
  QUILL_NODISCARD bool is_running() const noexcept
  {
    return _is_worker_running.load(std::memory_order_acquire);
  }

  /**
   * Access the rdtsc class from any thread to convert an rdtsc value to wall time
   */
  QUILL_NODISCARD uint64_t time_since_epoch(uint64_t rdtsc_value) const
  {
    if (QUILL_UNLIKELY(!_is_rdtsc_clock_config_valid.load(std::memory_order_relaxed)))
    {
      QUILL_THROW(
        QuillError{"Invalid config, When TSC clock is used BackendOptions::sleep_duration should "
                   "not be higher than BackendOptions::rdtsc_resync_interval"});
    }

    RdtscClock const* rdtsc_clock = _rdtsc_clock.load(std::memory_order_acquire);
    return rdtsc_clock ? rdtsc_clock->time_since_epoch_safe(rdtsc_value) : 0;
  }

  /**
   * Get the backend worker's thread id
   * @return the backend worker's thread id
   */
  QUILL_NODISCARD uint32_t get_backend_thread_id() const noexcept
  {
    return _worker_thread_id.load();
  }

  /***/
  QUILL_ATTRIBUTE_COLD static void validate_options(BackendOptions const& options)
  {
    if (options.sleep_duration.count() < 0)
    {
      QUILL_THROW(QuillError{"BackendOptions::sleep_duration must not be negative"});
    }

    if ((options.spin_wait_duration.count() < 0) || (options.spin_wait_duration > std::chrono::milliseconds{1}))
    {
      QUILL_THROW(QuillError{"BackendOptions::spin_wait_duration must be between 0 and 1 ms"});
    }

    if (options.log_timestamp_ordering_grace_period.count() < 0)
    {
      QUILL_THROW(
        QuillError{"BackendOptions::log_timestamp_ordering_grace_period must not be negative"});
    }

    constexpr int64_t max_microseconds_as_nanoseconds = (std::numeric_limits<int64_t>::max)() / 1'000ll;
    if (options.log_timestamp_ordering_grace_period.count() > max_microseconds_as_nanoseconds)
    {
      QUILL_THROW(
        QuillError{"BackendOptions::log_timestamp_ordering_grace_period is too large to represent "
                   "in nanoseconds"});
    }

    if (options.rdtsc_resync_interval.count() < 0)
    {
      QUILL_THROW(QuillError{"BackendOptions::rdtsc_resync_interval must not be negative"});
    }

    if (options.sink_min_flush_interval.count() < 0)
    {
      QUILL_THROW(QuillError{"BackendOptions::sink_min_flush_interval must not be negative"});
    }

    constexpr int64_t max_milliseconds_as_nanoseconds = (std::numeric_limits<int64_t>::max)() / 1'000'000ll;
    if (options.rdtsc_resync_interval.count() > max_milliseconds_as_nanoseconds)
    {
      QUILL_THROW(QuillError{
        "BackendOptions::rdtsc_resync_interval is too large to represent in nanoseconds"});
    }

    if (options.sink_min_flush_interval.count() > max_milliseconds_as_nanoseconds)
    {
      QUILL_THROW(QuillError{
        "BackendOptions::sink_min_flush_interval is too large to represent in nanoseconds"});
    }

    (void)BackendMdcState{options.mdc_format_pattern};

    size_t const soft_limit = (options.transit_events_soft_limit == 0) ? 1 : options.transit_events_soft_limit;
    size_t const hard_limit = (options.transit_events_hard_limit == 0) ? 1 : options.transit_events_hard_limit;

    if (soft_limit > hard_limit)
    {
      QUILL_THROW(QuillError{fmtquill::format(
        "transit_events_soft_limit ({}) cannot be greater than transit_events_hard_limit "
        "({}). Please ensure that the soft limit is less than or equal to the hard limit.",
        soft_limit, hard_limit)});
    }

    if (!is_power_of_two(hard_limit))
    {
      QUILL_THROW(QuillError{
        fmtquill::format("transit_events_hard_limit ({}) must be a power of two", hard_limit)});
    }

    size_t const requested_initial_capacity = static_cast<size_t>(options.transit_event_buffer_initial_capacity);
    size_t const rounded_initial_capacity = next_power_of_two(requested_initial_capacity);
    if ((requested_initial_capacity > hard_limit) || (rounded_initial_capacity > hard_limit))
    {
      QUILL_THROW(QuillError{fmtquill::format(
        "transit_event_buffer_initial_capacity ({}, rounded to {}) cannot be greater than "
        "transit_events_hard_limit ({})",
        options.transit_event_buffer_initial_capacity, rounded_initial_capacity, hard_limit)});
    }
  }

  /**
   * Starts the backend worker thread
   * @throws std::runtime_error, std::system_error on failures
   */
  QUILL_ATTRIBUTE_COLD void run(BackendOptions const& options)
  {
    _ensure_linker_retains_symbols();

    _has_worker_thread_exited.store(false);

    _process_id = std::to_string(get_process_id());

    validate_options(options);

    std::unique_ptr<BackendWorkerLock> backend_worker_lock;
    if (options.check_backend_singleton_instance)
    {
      backend_worker_lock = std::make_unique<BackendWorkerLock>(_process_id);
    }

    std::thread worker(
      [this, options]()
      {
        QUILL_TRY { _init(options); }
#if !defined(QUILL_NO_EXCEPTIONS)
        QUILL_CATCH(std::exception const& e)
        {
          _notify_error(options.error_notifier, e.what());
          std::terminate();
        }
        QUILL_CATCH_ALL()
        {
          _notify_error(options.error_notifier,
                        std::string{"Caught unhandled exception during backend initialization."});
          std::terminate();
        }
#endif

        QUILL_TRY
        {
          if (!_options.cpu_affinity.empty())
          {
            // Set cpu affinity if requested
            set_cpu_affinity(_options.cpu_affinity);
          }
        }
#if !defined(QUILL_NO_EXCEPTIONS)
        // The backend continues running without the affinity, prefix as a warning
        QUILL_CATCH(std::exception const& e)
        {
          _notify_error(_get_local_time_str() + " Quill WARNING: " + e.what());
        }
        QUILL_CATCH_ALL()
        {
          _notify_error(_get_local_time_str() + " Quill WARNING: Caught unhandled exception.");
        }
#endif

        QUILL_TRY
        {
          // Set the thread name to the desired name
          set_thread_name(_options.thread_name.data());
        }
#if !defined(QUILL_NO_EXCEPTIONS)
        // The backend continues running without the thread name, prefix as a warning
        QUILL_CATCH(std::exception const& e)
        {
          _notify_error(_get_local_time_str() + " Quill WARNING: " + e.what());
        }
        QUILL_CATCH_ALL()
        {
          _notify_error(_get_local_time_str() + " Quill WARNING: Caught unhandled exception.");
        }
#endif

        // All okay, set the backend worker thread running flag
        _is_worker_running.store(true);

        // Running
        while (QUILL_LIKELY(_is_worker_running.load(std::memory_order_relaxed)))
        {
          // main loop
          _run_guarded([&]() { _poll(); });
        }

        // Synchronise with BackendWorker::stop() before tearing down backend-owned state. The loop
        // above intentionally uses a relaxed load on the hot path; this acquire load is cold and
        // pairs with stop()'s exchange(false) so Quill API calls sequenced-before stop()
        // happen-before _exit() tears down the active backend state.
        QUILL_MAYBE_UNUSED bool const stopped = _is_worker_running.load(std::memory_order_acquire);
        QUILL_ASSERT(!stopped,
                     "Backend worker should only exit after stop() clears the running flag");

        // exit
        _run_guarded([&]() { _exit(); });

        // Before the thread-local destructors of this thread run: one that logs with immediate
        // flush would queue a flush that no backend processes, and stop() would wait forever
        _clear_backend_running_flag();
        _has_worker_thread_exited.store(true);
      });

    // Publish ownership only after thread creation succeeds. If std::thread construction throws,
    // the local singleton lock is released so a later start attempt can proceed.
    _backend_worker_lock = std::move(backend_worker_lock);

    // Move the worker ownership to our class
    _worker_thread.swap(worker);

    while (!_is_worker_running.load(std::memory_order_seq_cst))
    {
      // wait for the thread to start
      detail::sleep_for_ns(100'000ull); // 100 us
    }
  }

  /**
   * Stops the backend worker thread
   */
  QUILL_ATTRIBUTE_COLD void stop() noexcept
  {
    // Stop the backend worker
    if (!_is_worker_running.exchange(false))
    {
      // already stopped
      return;
    }

    // signal wake up the backend worker thread
    notify();

    // Wait the backend thread to join, if backend thread was never started it won't be joinable
    if (_worker_thread.joinable())
    {
      _worker_thread.join();
    }

    if (!_has_worker_thread_exited.load())
    {
      // The backend thread was terminated externally without completing its exit sequence.
      // This can happen on Windows when Quill is used inside a DLL
      // Drain any remaining log messages on this thread as a best-effort fallback.
      _run_guarded([&]() { _exit(); });
      _clear_backend_running_flag();
    }

    _worker_thread_id.store(0);
    _backend_worker_lock.reset(nullptr);

    // The worker thread has joined, so nothing else accesses this state
    _release_scratch_state();
    _release_option_callables();
  }

  /**
   * Wakes up the backend worker thread.
   * Thread safe to be called from any thread
   */
  void notify()
  {
#ifdef __MINGW32__
    // MinGW can deadlock if the mutex is released before cv.notify_one(),
    // so keep notify_one() inside the lock for MinGW
    std::lock_guard<std::mutex> lock{_wake_up_mutex};
    _wake_up_flag = true;
    _wake_up_cv.notify_one();
#else
    // Set the flag to indicate that the data is ready
    {
      std::lock_guard<std::mutex> lock{_wake_up_mutex};
      _wake_up_flag = true;
    }

    // Signal the condition variable to wake up the worker thread
    _wake_up_cv.notify_one();
#endif
  }

private:
  /**
   * Frees the worker's own state once the backend has stopped, so a later start() begins clean
   * and the memory grown during the run is released. The queues, sinks and loggers belong to the
   * managers and stay
   */
  QUILL_ATTRIBUTE_COLD void _release_scratch_state() noexcept
  {
    // A remove_logger_blocking() call whose request was read still waits for its flag: keep the
    // entries, so that a backend started later sets the flag when it removes the logger
    if (_logger_removal_flags.empty())
    {
      _release_memory(_logger_removal_flags);
    }

    _release_memory(_removed_loggers);
    _release_memory(_loggers_pending_removal);
    _logger_removal_reads_queues = false;
    _release_memory(_active_thread_contexts_cache);
    _release_memory(_thread_contexts_with_cached_transit_events);
    _release_memory(_batch_idle_thread_contexts);
    _release_memory(_new_thread_contexts);
    _batch_drained_thread_context = nullptr;
    _batch_interrupted = false;
    _release_memory(_active_sinks_cache);
    _active_sinks_cache_generation = 0;
    _named_arg_value_buffer = fmtquill::memory_buffer{};
    _named_args_template_cache.clear();
    _release_memory(_dynamic_metric_labels);
    _release_memory(_mdc_fields);
    _release_memory(_mdc_keys);

    // Empty after each record. A new store frees its memory, best effort as below
    QUILL_TRY { _format_args_store = DynamicFormatArgStore{}; }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL() {}
#endif
  }

  /**
   * Empties a container and frees its memory. Freeing is best effort: the empty container that
   * takes its place can allocate, e.g. an unordered_map with MSVC, and without memory for it the
   * container is only cleared
   */
  template <typename TContainer>
  static void _release_memory(TContainer& container) noexcept
  {
    container.clear();

    QUILL_TRY { TContainer{}.swap(container); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL() {}
#endif
  }

  /**
   * Destroys the callables of the options once the backend has stopped. They can be code of a
   * shared library that is unloaded before the next start, or before the process exits
   */
  QUILL_ATTRIBUTE_COLD void _release_option_callables() noexcept
  {
    _options.error_notifier = nullptr;
    _options.backend_worker_on_poll_begin = nullptr;
    _options.backend_worker_on_poll_end = nullptr;
    _options.check_printable_char = nullptr;
  }

  /** check_printable_char() evaluated once for each byte value */
  struct PrintableChars
  {
    std::array<bool, 256> printable{};
    bool printable_ascii{false}; /**< every byte from ' ' to '~' is printable */
  };

  /** A sink of the loggers */
  struct ActiveSink
  {
    Sink* sink;
    bool has_valid_logger; /**< false if only loggers that wait to be removed have the sink */
  };

  /** Runs `fn`, reporting an exception through error_notifier instead of propagating it */
  template <typename TFunction>
  void _run_guarded(TFunction&& fn)
  {
    QUILL_TRY { fn(); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(std::exception const& e) { _notify_error(e.what()); }
    QUILL_CATCH_ALL() { _notify_error(std::string{"Caught unhandled exception."}); }
#endif
  }

#if defined(QUILL_NO_EXCEPTIONS)
  /**
   * While it lives, a failure of QUILL_THROW_OR_RETURN on this thread is reported through
   * error_notifier, as the exception is with exceptions
   */
  struct ErrorReceiverScope
  {
    explicit ErrorReceiverScope(BackendWorker& backend_worker) noexcept
      : receiver{&ErrorReceiverScope::report, &backend_worker}
    {
      error_receiver() = &receiver;
    }

    ~ErrorReceiverScope() { error_receiver() = nullptr; }

    static void report(void* backend_worker, char const* message)
    {
      static_cast<BackendWorker*>(backend_worker)->_notify_error(std::string{message});
    }

    ErrorReceiver const receiver;
  };
#endif

  QUILL_ATTRIBUTE_HOT void _invoke_poll_hook(std::function<void()> const& hook)
  {
    _run_guarded([&]() { hook(); });
  }

  /***/
  QUILL_ATTRIBUTE_HOT void _invoke_poll_end_once(bool& poll_end_called)
  {
    if (poll_end_called)
    {
      return;
    }

    poll_end_called = true;
    _invoke_poll_hook(_options.backend_worker_on_poll_end);
  }

  /**
   * Formats the current local time as "HH:MM:SS", matching the prefix used by the
   * "Quill INFO:" queue notifications
   */
  QUILL_NODISCARD static std::string _get_local_time_str()
  {
    char ts[24];
    time_t t = time(nullptr);
    tm p;
    localtime_rs(std::addressof(t), std::addressof(p));

    // Not %X, which a locale can make longer than the buffer
    size_t const length = strftime(ts, sizeof(ts), "%H:%M:%S", std::addressof(p));
    return std::string{ts, length};
  }

  /** Reports an error through BackendOptions::error_notifier */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _notify_error(std::string const& error_message)
  {
    _notify_error(_options.error_notifier, error_message);
  }

  /** Reports a timestamp pattern that is formatted with strftime() on every call, once per formatter */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _notify_pattern_formatter_warning(PatternFormatter const& pattern_formatter)
  {
    if (!pattern_formatter.timestamp_pattern_warning().empty())
    {
      _notify_error(_get_local_time_str() + " Quill WARNING: " + pattern_formatter.timestamp_pattern_warning());
    }
  }

  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _notify_error(std::function<void(std::string const&)> const& error_notifier,
                                                         std::string const& error_message)
  {
    if (!static_cast<bool>(error_notifier))
    {
      return;
    }

    auto const now = std::chrono::steady_clock::now();
    if ((error_message == _last_error_notification) && (now < _next_error_notification_time))
    {
      return;
    }

    _last_error_notification = error_message;
    _next_error_notification_time = now + std::chrono::seconds{5};

    QUILL_TRY
    {
      if (_draining_shutdown_diagnostics)
      {
        detail::backend_options_default_error_notifier(error_message);
      }
      else
      {
        error_notifier(error_message);
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Swallow exceptions from the user-provided error_notifier to prevent
      // infinite loops when both formatting and the notifier throw.
    }
#endif
  }

  /**
   * Calls some functions that we forward declare on the backend and tries to ensure the linker
   * includes the necessary symbols
   */
  QUILL_ATTRIBUTE_COLD static void _ensure_linker_retains_symbols()
  {
    // Calls to ensure it is retained by the linker.
    QUILL_MAYBE_UNUSED static auto thread_name = get_thread_name();
    (void)thread_name;

#if defined(_WIN32)
    std::wstring const dummy = L"dummy";
    QUILL_MAYBE_UNUSED static auto encode1 = utf8_encode(dummy);
    (void)encode1;

    QUILL_MAYBE_UNUSED static auto encode2 =
      utf8_encode(reinterpret_cast<std::byte const*>(dummy.data()), dummy.size());
    (void)encode2;
#endif
  }

  /**
   * Backend worker thread main function
   */
  QUILL_ATTRIBUTE_HOT void _poll()
  {
#if defined(QUILL_NO_EXCEPTIONS)
    ErrorReceiverScope const error_receiver_scope{*this};
#endif

    // poll hook
    bool poll_end_called = false;
    if (QUILL_UNLIKELY(static_cast<bool>(_options.backend_worker_on_poll_begin)))
    {
      _invoke_poll_hook(_options.backend_worker_on_poll_begin);
    }

    // load all contexts locally
    _update_active_thread_contexts_cache();

    // A batch starts with a full check, so only a batch in progress needs the new threads
    _new_thread_contexts.clear();

    // On every poll, not only an idle one: threads that keep logging can leave no idle poll for
    // as long as they do. Both return after one load when nothing waits to be removed
    _cleanup_invalidated_thread_contexts();
    _cleanup_invalidated_loggers();

    // Read all frontend queues and cache the log statements and the metadata as TransitEvents
    size_t const cached_transit_events_count = _populate_transit_events_from_frontend_queues(true);

    if (cached_transit_events_count != 0)
    {
      // there are cached events to process
      if ((cached_transit_events_count < _options.transit_events_soft_limit) && !_batch_interrupted)
      {
        // process a single transit event, then give priority to reading the frontend queues again
        _process_lowest_timestamp_transit_event();
      }
      else
      {
        // we want to process a batch of events.
        _process_transit_events_batch(cached_transit_events_count, true);
      }
    }
    else
    {
      // No cached transit events to process, minimal thread workload.

      // force flush all remaining messages
      _flush_and_run_active_sinks(true, _options.sink_min_flush_interval, SinkFlushReason::Periodic);

      // check for any dropped events / blocked threads
      _check_failure_counter();

      // This is useful when BackendTscClock is used to keep it up to date
      _resync_rdtsc_clock();

      // Also check if all queues are empty
      bool const queues_and_events_empty = _check_frontend_queues_and_cached_transit_events_empty();
      if (queues_and_events_empty)
      {
        _try_shrink_empty_transit_event_buffers();
      }

      // No record was read, so a queue that is not empty holds a record that waits for its grace
      // period. The backend sleeps until it can be written instead of polling without a pause,
      // which a thread that logs at a steady rate would keep doing for as long as it logs
      bool const waiting_for_grace_period = !queues_and_events_empty &&
        (_options.sleep_duration.count() != 0) &&
        (_options.log_timestamp_ordering_grace_period.count() != 0);

      if (queues_and_events_empty || waiting_for_grace_period)
      {
        // poll hook
        if (QUILL_UNLIKELY(static_cast<bool>(_options.backend_worker_on_poll_end)))
        {
          _invoke_poll_end_once(poll_end_called);
        }

        // There is nothing to do for now, and we can let this thread sleep for a while
        if (_options.sleep_duration.count() != 0)
        {
          std::unique_lock<std::mutex> lock{_wake_up_mutex};

          // Wait for a timeout or a notification to wake up. Clamp the timeout so that
          // steady_clock::now() + timeout cannot overflow, which makes wait_for() return at once
          // and turns e.g. a nanoseconds::max() "sleep until notified" setting into a busy spin.
          constexpr std::chrono::nanoseconds max_sleep_duration{std::chrono::hours{24}};
          std::chrono::nanoseconds timeout = (std::min)(_options.sleep_duration, max_sleep_duration);

          if (waiting_for_grace_period)
          {
            // Each record that waits is due within one grace period
            timeout = (std::min)(timeout, std::chrono::nanoseconds{_options.log_timestamp_ordering_grace_period});
          }

          _wake_up_cv.wait_for(lock, timeout, [this] { return _wake_up_flag; });

          // set the flag back to false since we woke up here
          _wake_up_flag = false;

          // After waking up resync rdtsc clock again and resume
          _resync_rdtsc_clock();
        }
        else if (_options.enable_yield_when_idle)
        {
          detail::yield_thread();
        }
        else if (_options.spin_wait_duration.count() != 0)
        {
          // Reading the queues again at once would keep taking their cache lines from the
          // threads that log, see BackendOptions::spin_wait_duration
          auto const deadline = std::chrono::steady_clock::now() + _options.spin_wait_duration;

          do
          {
            cpu_pause();
          } while (std::chrono::steady_clock::now() < deadline);
        }
      }
    }

    // poll hook
    if (QUILL_UNLIKELY(static_cast<bool>(_options.backend_worker_on_poll_end)))
    {
      _invoke_poll_end_once(poll_end_called);
    }
  }

  /**
   * Logging thread init function
   */
  QUILL_ATTRIBUTE_COLD void _init(BackendOptions const& options)
  {
    _options = options;
    _process_id = std::to_string(get_process_id());
    _draining_shutdown_diagnostics = false;
    _last_error_notification.clear();
    _next_error_notification_time = std::chrono::steady_clock::now();
    _is_rdtsc_clock_config_valid.store(_options.sleep_duration <= _options.rdtsc_resync_interval,
                                       std::memory_order_relaxed);

    // ManualBackendWorker::init() calls _init() directly, so validate here as well.
    validate_options(_options);

    // Evaluate the printable-character predicate once per byte value, instead of calling the
    // std::function for every character of every formatted message.
    if (_options.check_printable_char)
    {
      for (size_t c = 0; c < _printable_chars.printable.size(); ++c)
      {
        // A predicate that throws for a byte marks it non-printable instead of terminating here,
        // in the backend startup, for a byte the application may never log
        _printable_chars.printable[c] = false;
        QUILL_TRY
        {
          _printable_chars.printable[c] =
            _options.check_printable_char(static_cast<char>(static_cast<unsigned char>(c)));
        }
#if !defined(QUILL_NO_EXCEPTIONS)
        QUILL_CATCH_ALL() {}
#endif
      }

      _printable_chars.printable_ascii = true;
      for (size_t c = ' '; c <= '~'; ++c)
      {
        _printable_chars.printable_ascii &= _printable_chars.printable[c];
      }
    }

    (void)get_thread_name();

    // Keeps get_scoped_thread_context_impl() and the two flags of LoggerBase emitted with the
    // backend, in both worker modes, for compilers without QUILL_ATTRIBUTE_USED (MSVC). The
    // pointers must be volatile: MSVC drops an unused address and then does not emit the function,
    // so the files that log fail to link. The first is not called, which would give this thread a
    // thread context, and calls of the flags below can be inlined
    auto const volatile scoped_thread_context_impl{&get_scoped_thread_context_impl};
    auto const volatile backend_thread_flag_impl{&backend_thread_flag};
    auto const volatile backend_running_flag_impl{&backend_running_flag};
    (void)scoped_thread_context_impl;
    (void)backend_thread_flag_impl;
    (void)backend_running_flag_impl;

    // Zero limits make no sense as we can't process anything; normalize them to 1
    if (_options.transit_events_hard_limit == 0)
    {
      _options.transit_events_hard_limit = 1;
    }

    if (_options.transit_events_soft_limit == 0)
    {
      _options.transit_events_soft_limit = 1;
    }

    _last_output_timestamp = 0;
    _last_custom_clock_output_timestamp = 0;
    _advised_grace_period_us = static_cast<uint64_t>(_options.log_timestamp_ordering_grace_period.count());

    // Backend::stop() releases the worker's cache, but thread-local contexts can
    // outlive the backend thread and be reused after a later Backend::start().
    // Refresh unconditionally so existing frontend queues are visible again.
    _update_active_thread_contexts_cache(true);
    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      thread_context->_timestamp_ordering_grace_deadline = 0;
      if (thread_context->_backend_mdc_state)
      {
        thread_context->_backend_mdc_state->set_format_pattern(_options.mdc_format_pattern);
      }
    }

    // Cache this thread's id only after initialization has succeeded. ManualBackendWorker::init()
    // calls this function on the caller thread and can propagate validation errors.
    uint32_t const worker_thread_id = get_thread_id();
    _worker_thread_id.store(worker_thread_id);
    LoggerBase::set_current_thread_is_backend_thread(true);
    LoggerBase::set_backend_running(true);
  }

  /***/
  void _clear_backend_thread_flag() noexcept
  {
    LoggerBase::set_current_thread_is_backend_thread(false);
  }

  /**
   * Called once the final drain has finished, so flush_log() and remove_logger_blocking() return
   * instead of queuing a request that no backend would process and waiting for it forever.
   */
  void _clear_backend_running_flag() noexcept { LoggerBase::set_backend_running(false); }

  /**
   * Logging thread exit function that flushes everything after stop() is called
   */
  QUILL_ATTRIBUTE_COLD void _exit()
  {
#if defined(QUILL_NO_EXCEPTIONS)
    ErrorReceiverScope const error_receiver_scope{*this};
#endif

    while (true)
    {
      bool const queues_and_events_empty = (!_options.wait_for_queues_to_empty_before_exit) ||
        _check_frontend_queues_and_cached_transit_events_empty();

      if (queues_and_events_empty)
      {
        // we are done, all queues are now empty
        _check_failure_counter();
        _flush_and_run_active_sinks(false, std::chrono::milliseconds{0}, SinkFlushReason::Final, true);
        bool const removed_loggers = _cleanup_invalidated_loggers(true);

        if ((_draining_shutdown_diagnostics && !removed_loggers) || !_options.wait_for_queues_to_empty_before_exit ||
            _check_frontend_queues_and_cached_transit_events_empty())
        {
          break;
        }

        // Include close-callback diagnostics. Further errors go to stderr to avoid a retry loop.
        _draining_shutdown_diagnostics = true;
        continue;
      }

      // The frontend threads are expected to have stopped logging, so there is nothing to wait for
      size_t const cached_transit_events_count = _populate_transit_events_from_frontend_queues(false);
      if (cached_transit_events_count > 0)
      {
        _process_transit_events_batch(cached_transit_events_count, false);
      }
    }

    // Publish that no active clock is available so calls made after stop use their documented
    // fallback. The clock remains owned by _rdtsc_clock_owner: a concurrent reader may already
    // have loaded its address and must be allowed to finish. A subsequent start reconfigures,
    // resynchronizes, and republishes the same stable allocation.
    _rdtsc_clock.store(nullptr, std::memory_order_release);

    _cleanup_invalidated_thread_contexts();

    _draining_shutdown_diagnostics = false;
    _clear_backend_thread_flag();
  }

  /**
   * Populates the local transit event buffer
   * @param apply_grace_period false to read the records that are still within
   * log_timestamp_ordering_grace_period as well
   */
  QUILL_ATTRIBUTE_HOT size_t _populate_transit_events_from_frontend_queues(bool apply_grace_period)
  {
    auto const [ts_now, steady_ts_now] = _grace_period_cutoffs(apply_grace_period);

    size_t total_cached_transit_events_count{0};
    _thread_contexts_with_cached_transit_events.clear();

    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      QUILL_ASSERT(thread_context->has_unbounded_queue_type() || thread_context->has_bounded_queue_type(),
                   "Invalid queue type in BackendWorker::_read_and_decode_frontend_queues()");

      size_t cached_transit_events_count{0};

      // A record that waits here is newer than every cached one, so only a batch needs to know,
      // see _batch_timestamp_limit
      bool head_deferred{false};

      if (thread_context->has_unbounded_queue_type())
      {
        cached_transit_events_count =
          _read_and_decode_frontend_queue(thread_context->get_spsc_queue_union().unbounded_spsc_queue,
                                          thread_context, ts_now, steady_ts_now, head_deferred);
      }
      else if (thread_context->has_bounded_queue_type())
      {
        cached_transit_events_count =
          _read_and_decode_frontend_queue(thread_context->get_spsc_queue_union().bounded_spsc_queue,
                                          thread_context, ts_now, steady_ts_now, head_deferred);
      }

      if (cached_transit_events_count != 0)
      {
        _thread_contexts_with_cached_transit_events.push_back(thread_context);
        total_cached_transit_events_count += cached_transit_events_count;
      }
    }

    return total_cached_transit_events_count;
  }

  /**
   * @param apply_grace_period false to read the records that are still within
   * log_timestamp_ordering_grace_period as well
   * @return the cutoffs of a read of the queues: the newest timestamp that can be read, which is
   * the greatest value when there is no grace period, and the steady time of the read
   */
  QUILL_NODISCARD std::pair<uint64_t, uint64_t> _grace_period_cutoffs(bool apply_grace_period) const noexcept
  {
    if (!apply_grace_period || !_options.log_timestamp_ordering_grace_period.count())
    {
      return {(std::numeric_limits<uint64_t>::max)(), 0};
    }

    // Reuse both clock samples for every queue. Sample steady time first so a pause between
    // these reads cannot make deadline checks use a later instant than the wall-clock cutoff.
    uint64_t const steady_ts_now = detail::get_steady_time_ns();
    uint64_t const system_time_ns = detail::get_system_time_ns();
    uint64_t const grace_period_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(_options.log_timestamp_ordering_grace_period)
        .count());

    return {(system_time_ns > grace_period_ns) ? (system_time_ns - grace_period_ns) : 0u, steady_ts_now};
  }

  /**
   * Deserialize messages from the raw SPSC queue
   * @param frontend_queue queue
   * @param thread_context thread context
   * @param ts_now timestamp now
   * @param steady_ts_now steady-clock cutoff shared by this scan
   * @param head_deferred set to true when the reading stops at a record that waits for the grace
   * period, which is newer than ts_now
   * @return size of the transit_event_buffer
   */
  template <typename TFrontendQueue>
  QUILL_ATTRIBUTE_HOT size_t _read_and_decode_frontend_queue(TFrontendQueue& frontend_queue,
                                                             ThreadContext* thread_context, uint64_t ts_now,
                                                             uint64_t steady_ts_now, bool& head_deferred)
  {
    // Note: The producer commits only complete messages to the queue.
    // Therefore, if even a single byte is present in the queue, it signifies a full message.
    size_t const queue_capacity = frontend_queue.capacity();
    size_t total_bytes_read{0};

    // Reads a maximum of one full frontend queue or up to the transit events' hard limit to
    // prevent getting stuck on the same producer. The buffer size is checked before each read so
    // that a buffer already at the hard limit does not accept another event and expand past it
    while ((total_bytes_read < queue_capacity) &&
           (thread_context->_transit_event_buffer->size() < _options.transit_events_hard_limit))
    {
      std::byte* read_pos;

      if constexpr (std::is_same_v<TFrontendQueue, UnboundedSPSCQueue>)
      {
        read_pos = _read_unbounded_frontend_queue(frontend_queue, thread_context);
      }
      else
      {
        read_pos = frontend_queue.prepare_read();
      }

      if (!read_pos)
      {
        // Exit loop nothing to read
        break;
      }

      std::byte const* const read_begin = read_pos;

      if (!_populate_transit_event_from_frontend_queue(read_pos, thread_context, ts_now, steady_ts_now, head_deferred))
      {
        // If _get_transit_event_from_queue returns false, stop reading
        break;
      }

      // Finish reading
      QUILL_ASSERT(
        read_pos >= read_begin,
        "read_pos must be >= read_begin in BackendWorker::_read_and_decode_frontend_queue()");

      auto const bytes_read = static_cast<size_t>(read_pos - read_begin);
      frontend_queue.finish_read(bytes_read);
      total_bytes_read += bytes_read;
    }

    if (total_bytes_read != 0)
    {
      // If we read something from the queue, we commit all the reads together at the end.
      // This strategy enhances cache coherence performance by updating the shared atomic flag
      // only once.
      frontend_queue.commit_read();
    }

    return thread_context->_transit_event_buffer->size();
  }

  /**
   * Decodes the name and labels of a dynamic metric record. Not inlined into the decode loop, which
   * runs for every record: there it made the other records execute more instructions
   * @return false if the record is dropped because a label could not be copied
   */
  QUILL_NOINLINE bool _decode_dynamic_metric(std::byte*& read_pos, TransitEvent* transit_event)
  {
    std::string_view const metric_name = Codec<std::string_view>::decode_arg(read_pos);
    size_t const label_count = Codec<size_t>::decode_arg(read_pos);
    size_t remaining_labels = label_count;

    QUILL_TRY
    {
      // Keep unused slots too, so smaller records do not discard their string capacity.
      if (_dynamic_metric_labels.size() < label_count)
      {
        _dynamic_metric_labels.resize(label_count);
      }

      while (remaining_labels != 0)
      {
        MetricLabel& label = _dynamic_metric_labels[label_count - remaining_labels];
        std::string_view const key = Codec<std::string>::decode_arg(read_pos);
        std::string_view const value = Codec<std::string>::decode_arg(read_pos);
        --remaining_labels;

        label.key.assign(key);
        label.value.assign(value);
      }

      transit_event->macro_metadata = MetricManager::instance().create_or_get_dynamic_metric(
        metric_name, _dynamic_metric_labels, label_count);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(std::exception const& e)
    {
      // String views consume the remaining fields without allocating if a copy failed.
      while (remaining_labels != 0)
      {
        (void)Codec<std::string>::decode_arg(read_pos);
        (void)Codec<std::string>::decode_arg(read_pos);
        --remaining_labels;
      }

      _notify_error(e.what());
      return false;
    }
#endif

    return true;
  }

  /** Reads word `index` of a record header: timestamp, metadata, logger and decoder or value */
  QUILL_NODISCARD static uint64_t _load_header_word(std::byte const* header, size_t index) noexcept
  {
    uint64_t word;
    std::memcpy(&word, header + (index * sizeof(uint64_t)), sizeof(word));
    return word;
  }

  /***/
  QUILL_ATTRIBUTE_HOT bool _populate_transit_event_from_frontend_queue(std::byte*& read_pos,
                                                                       ThreadContext* thread_context,
                                                                       uint64_t ts_now, uint64_t steady_ts_now,
                                                                       bool& head_deferred)
  {
    QUILL_ASSERT(thread_context->_transit_event_buffer,
                 "transit_event_buffer is nullptr in "
                 "BackendWorker::_populate_transit_event_from_frontend_queue()");

    // Clear the decoded arguments on every exit. If decoding throws, the record stays in the
    // queue and is decoded again on the next poll, which must not append to stale arguments,
    // and must find the objects that a DeferredFormatCodec formats in the queue alive.
    struct FormatArgsStoreClearer
    {
      ~FormatArgsStoreClearer() { store.clear(destroy_queued_objects); }
      DynamicFormatArgStore& store;
      bool destroy_queued_objects;
    } format_args_store_clearer{_format_args_store, false};

    // Allocate a new TransitEvent or use an existing one to store the message from the queue
    TransitEvent* transit_event{nullptr};

    QUILL_TRY { transit_event = thread_context->_transit_event_buffer->back(); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Growing the transit event buffer failed (allocation failure). Nothing has been consumed
      // from the queue yet, so leave the message where it is and stop reading this queue. The
      // poll loop keeps processing already-cached events, which frees buffer slots so a later
      // attempt succeeds at the current capacity without allocating.
      // Pass a literal here: formatting a message could allocate and throw again, and an
      // exception escaping this handler would skip event processing and prevent recovery.
      _notify_error(
        "Quill ERROR: Failed to expand the transit event buffer (allocation failure). "
        "The log message remains in the thread queue and will be retried");
      return false;
    }
#endif

    QUILL_ASSERT(
      transit_event,
      "transit_event is nullptr in BackendWorker::_populate_transit_event_from_frontend_queue()");

    static_assert(sizeof(FormatArgsDecoder) == sizeof(uintptr_t),
                  "FormatArgsDecoder must fit in uintptr_t for packed header decoding");
    static_assert(sizeof(uintptr_t) <= sizeof(uint64_t),
                  "Packed header decoding requires pointers to fit in 64 bits");

    // Load each header word straight from the queue. Copying the header to a local array first
    // made GCC reload the middle words from the stack with one wider load, which stalls on store
    // forwarding.
    std::byte const* const header = read_pos;
    read_pos += header_size;

    transit_event->timestamp = _load_header_word(header, 0);
    transit_event->macro_metadata =
      reinterpret_cast<MacroMetadata const*>(static_cast<uintptr_t>(_load_header_word(header, 1)));
    transit_event->logger_base =
      reinterpret_cast<LoggerBase*>(static_cast<uintptr_t>(_load_header_word(header, 2)));

    QUILL_ASSERT(transit_event->logger_base,
                 "transit_event->logger_base is nullptr after memcpy from queue");

    ClockSourceType const clock_source = transit_event->logger_base->_clock_source;

    QUILL_ASSERT(clock_source == ClockSourceType::Tsc || clock_source == ClockSourceType::System ||
                   clock_source == ClockSourceType::User,
                 "Logger has an invalid ClockSourceType");

    // Runtime custom clocks use User for dispatch; their timestamp format is independent.
    TimestampType const timestamp_type = (clock_source == ClockSourceType::Tsc)
      ? TimestampType::TscTicks
      : (transit_event->logger_base->_user_clock ? transit_event->logger_base->_user_clock->timestamp_type()
                                                 : TimestampType::EpochNanoseconds);

    QUILL_ASSERT(timestamp_type == TimestampType::TscTicks || timestamp_type == TimestampType::EpochNanoseconds ||
                   timestamp_type == TimestampType::WallClockNanoseconds,
                 "Clock returned an invalid TimestampType");

    if (timestamp_type == TimestampType::TscTicks)
    {
      // If using the rdtsc clock, convert the value to nanoseconds since epoch.
      // This conversion ensures that every transit inserted in the buffer below has a timestamp in
      // nanoseconds since epoch, allowing compatibility with Logger objects using different clocks.
      if (QUILL_UNLIKELY(!_rdtsc_clock.load(std::memory_order_relaxed)))
      {
        // Lazy initialization of rdtsc clock on the backend thread only if the user decides to use
        // it. Calibrating the tick rate the first time takes about 10 ms.
        if (!_rdtsc_clock_owner)
        {
          _rdtsc_clock_owner = std::make_unique<RdtscClock>(_options.rdtsc_resync_interval);
        }
        else
        {
          _rdtsc_clock_owner->reconfigure(_options.rdtsc_resync_interval);
        }

        // Publish only after construction or reconfiguration has completed. The allocation remains
        // stable across every backend stop/start cycle.
        _rdtsc_clock.store(_rdtsc_clock_owner.get(), std::memory_order_release);
        _last_rdtsc_resync_time = std::chrono::steady_clock::now();
      }

      // Convert the rdtsc value to nanoseconds since epoch.
      transit_event->timestamp =
        _rdtsc_clock.load(std::memory_order_relaxed)->time_since_epoch(transit_event->timestamp);
    }

    bool const is_mdc_event = (transit_event->macro_metadata->event() == MacroMetadata::Event::MdcSet) ||
      (transit_event->macro_metadata->event() == MacroMetadata::Event::MdcErase) ||
      (transit_event->macro_metadata->event() == MacroMetadata::Event::MdcClear);

    // Custom epoch time is authoritative; built-in clocks and custom clocks of raw ticks or of wall
    // time use normal ordering. An MDC event changes the state of its thread and is not written,
    // so it does not wait either
    if (!is_mdc_event &&
        (clock_source != ClockSourceType::User || timestamp_type != TimestampType::EpochNanoseconds) &&
        (ts_now != (std::numeric_limits<uint64_t>::max)()))
    {
      // We only check against `ts_now` for real timestamps, not custom epoch timestamps by the
      // user, and when the grace period is enabled

      uint64_t const grace_period_ns =
        static_cast<uint64_t>(_options.log_timestamp_ordering_grace_period.count()) * 1'000u;

      // A new deadline starts at the actual observation time. Existing deadlines are checked
      // against the scan's shared cutoff, even if the backend is descheduled between queues.
      auto const [defer_timestamp, next_deadline] = should_defer_timestamp(
        transit_event->timestamp, ts_now, grace_period_ns,
        thread_context->_timestamp_ordering_grace_deadline, steady_ts_now, detail::get_steady_time_ns);

      thread_context->_timestamp_ordering_grace_deadline = next_deadline;

      if (QUILL_UNLIKELY(defer_timestamp))
      {
        // Leave this record queued until the grace window expires.
        head_deferred = true;
        return false;
      }
    }

    if (transit_event->macro_metadata->event() == MacroMetadata::Event::DynamicMetric)
    {
      if (!_decode_dynamic_metric(read_pos, transit_event))
      {
        return true;
      }
    }

    if (transit_event->macro_metadata->event() != MacroMetadata::Event::Metric)
    {
      uintptr_t const decoder_bits = static_cast<uintptr_t>(_load_header_word(header, 3));
      FormatArgsDecoder format_args_decoder;
      std::memcpy(&format_args_decoder, &decoder_bits, sizeof(format_args_decoder));

      if (is_mdc_event)
      {
        _apply_mdc_event(*thread_context, transit_event->macro_metadata->event(), format_args_decoder, read_pos);
      }
      else
      {
        MacroMetadata::Event const record_event = transit_event->macro_metadata->event();
        bool const is_static_runtime_metadata =
          (record_event == MacroMetadata::Event::LogWithStaticRuntimeMetadata);
        bool const is_dynamic_runtime_metadata =
          (record_event == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy) ||
          (record_event == MacroMetadata::Event::LogWithRuntimeMetadataShallowCopy) ||
          (record_event == MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy);

        if (is_static_runtime_metadata || is_dynamic_runtime_metadata)
        {
          _apply_runtime_metadata(read_pos, transit_event);
        }

        // we need to check and do not try to format the flush events as that wouldn't be valid,
        // nor the binary records, which are written as they are
        if ((transit_event->macro_metadata->event() != MacroMetadata::Event::Flush) &&
            (transit_event->macro_metadata->event() != MacroMetadata::Event::LoggerRemovalRequest) &&
            (transit_event->macro_metadata->event() != MacroMetadata::Event::Binary))
        {
          format_args_decoder(read_pos, _format_args_store);

          MacroMetadata const& macro_metadata = *transit_event->macro_metadata;

          // The message is formatted where it is kept, after the messages of the buffered events
          fmtquill::detail::buffer<char>& formatted_msg =
            thread_context->_transit_event_buffer->back_message();

          // The arguments are decoded. A failure from here on, e.g. to allocate, is written in
          // place of the message, and the record is not decoded a second time
          QUILL_TRY
          {
            if (!macro_metadata.has_named_args())
            {
              // The metadata stores the length of its format string. fmt measures a string that is
              // passed as a pointer alone for every record, one byte at a time with MSVC
              _populate_formatted_log_message(transit_event, formatted_msg, macro_metadata.message_format(),
                                              macro_metadata.message_format_size(), nullptr);
            }
            else if (is_dynamic_runtime_metadata)
            {
              // Runtime metadata format strings are user generated and can be unique per call;
              // caching them would grow the cache without bound for the lifetime of the backend, so
              // process them without caching
              auto const [message_format, arg_names] = process_named_args_format_message(std::string_view{
                macro_metadata.message_format(), macro_metadata.message_format_size()});

              (void)_populate_formatted_named_args(transit_event, arg_names);
              _populate_formatted_log_message(transit_event, formatted_msg, message_format.data(),
                                              message_format.size(), nullptr);
              _sanitize_named_arg_values(transit_event);
            }
            else
            {
              NamedArgsTemplate const& named_args_template =
                _named_args_template_cache.get(macro_metadata.message_format());

              // Each argument is formatted once into the value of its named argument, and the
              // message is built from these values
              bool const has_all_values =
                _populate_formatted_named_args(transit_event, named_args_template.arg_names());

              std::string const& positional_format = named_args_template.format();

              _populate_formatted_log_message(
                transit_event, formatted_msg, positional_format.data(), positional_format.size(),
                (has_all_values && named_args_template.can_build_from_values()) ? &named_args_template : nullptr);

              _sanitize_named_arg_values(transit_event);
            }

            _set_transit_event_mdc(*thread_context, transit_event);
          }
#if !defined(QUILL_NO_EXCEPTIONS)
          QUILL_CATCH(std::exception const& e)
          {
            _set_format_error_message(transit_event, formatted_msg, e.what());
            _clear_named_args(transit_event);
          }
          QUILL_CATCH_ALL()
          {
            _set_format_error_message(transit_event, formatted_msg, "Caught unhandled exception.");
            _clear_named_args(transit_event);
          }
#endif
        }
        else if (transit_event->macro_metadata->event() == MacroMetadata::Event::Binary)
        {
          // The bytes are kept where a formatted message is, until the event is processed
          std::string_view const bytes = Codec<std::string_view>::decode_arg(read_pos);

          QUILL_TRY
          {
            thread_context->_transit_event_buffer->back_message().append(
              bytes.data(), bytes.data() + bytes.size());
          }
#if !defined(QUILL_NO_EXCEPTIONS)
          QUILL_CATCH_ALL()
          {
            // There is no memory for the bytes. The record has been read from the queue, so it is
            // dropped: leaving it there to be read again would hold up the events behind it, and
            // those that are already buffered, for as long as the memory is not available.
            // The report is best effort. Its message needs memory too, and an exception that
            // leaves this handler would put the record back in the way
            QUILL_TRY
            {
              _notify_error(
                "Quill ERROR: Failed to allocate memory for a binary record. The record is "
                "dropped");
            }
            QUILL_CATCH_ALL() {}

            return true;
          }
#endif
        }
        else if (transit_event->macro_metadata->event() == MacroMetadata::Event::Flush)
        {
          // if this is a flush event then we do not need to format anything for the
          // transit_event, but we need to set the transit event's flush_flag pointer instead
          uintptr_t flush_flag_tmp;
          std::memcpy(&flush_flag_tmp, read_pos, sizeof(uintptr_t));
          transit_event->set_flush_flag(reinterpret_cast<std::atomic<bool>*>(flush_flag_tmp));
          read_pos += sizeof(uintptr_t);
        }
        else if (transit_event->macro_metadata->event() == MacroMetadata::Event::LoggerRemovalRequest)
        {
          // Store the logger name and the sync flag
          uintptr_t logger_removal_flag_tmp;
          std::memcpy(&logger_removal_flag_tmp, read_pos, sizeof(uintptr_t));
          read_pos += sizeof(uintptr_t);
          std::string_view const logger_name = Codec<std::string>::decode_arg(read_pos);

          _logger_removal_flags.emplace(
            std::string{logger_name}, reinterpret_cast<std::atomic<bool>*>(logger_removal_flag_tmp));
        }
        else
        {
          QUILL_ASSERT(
            false,
            "Unhandled event type in BackendWorker::_populate_transit_event_from_frontend_queue()");
        }
      }
    }
    else
    {
      uint64_t const metric_value_bits = _load_header_word(header, 3);
      double metric_value;
      std::memcpy(&metric_value, &metric_value_bits, sizeof(metric_value));
      transit_event->set_metric_value(metric_value);
    }

    if (!is_mdc_event)
    {
      // commit this transit event
      thread_context->_transit_event_buffer->push_back();
    }

    // The record is consumed and is not decoded again
    format_args_store_clearer.destroy_queued_objects = true;

    return true;
  }

  /**
   * Writes the cached events in timestamp order, and reads on the way the queues that can hold an
   * older record, see has_pending_events_for_caching_when_transit_event_buffer_empty()
   *
   * A read that leaves a record waiting for the grace period limits the rest of the batch to the
   * events up to its cutoff, see _batch_timestamp_limit
   * @param max_events the most events the batch writes: the number cached when it starts. The
   * records read during the batch do not extend it, so that the threads that keep logging cannot
   * keep the backend from its other work, e.g. removing a logger, or from returning from a poll.
   * It is also the most queue reads that take records in the batch, as such a read formats them
   * @param apply_grace_period false to read the records that are still within
   * log_timestamp_ordering_grace_period as well
   */
  QUILL_ATTRIBUTE_HOT void _process_transit_events_batch(size_t max_events, bool apply_grace_period)
  {
    _batch_full_check_needed = true;
    _batch_timestamp_limit = (std::numeric_limits<uint64_t>::max)();
    _batch_reads_left = max_events;
    size_t processed_events{0};

    // We need to be cautious because there are log messages in the lock-free queues that have
    // not yet been cached in the transit event buffer. Logging only the cached messages can
    // result in out-of-order log entries, as messages with lower timestamps in the queue might
    // be missed.
    while ((processed_events < max_events) &&
           !has_pending_events_for_caching_when_transit_event_buffer_empty(apply_grace_period) &&
           _process_lowest_timestamp_transit_event(_batch_timestamp_limit))
    {
      ++processed_events;
    }

    // A batch that ran out of its budget goes on at the next poll, also with fewer events cached
    // than transit_events_soft_limit. Writing one event per poll instead costs a read of every
    // queue for each event, which does not keep up with a backlog of many threads
    _batch_interrupted = ((processed_events == max_events) || (_batch_reads_left == 0)) &&
      !_thread_contexts_with_cached_transit_events.empty();
  }

  /** The queue reads of one batch check */
  struct BatchReads
  {
    uint64_t ts_now{0};        /** The cutoffs of the reads, sampled at the first read */
    uint64_t steady_ts_now{0}; /** See _grace_period_cutoffs() */
    bool apply_grace_period{true};
    bool cutoffs_sampled{false};
    bool look_again{false}; /** A queue was read or the contexts were listed in the current pass */
  };

  /**
   * Called before a batch writes its next event. A thread that has nothing cached but has records
   * in its queue is read now, as at the start of a poll, so that its oldest record is among the
   * events that the next one is picked from. A thread that starts logging during a backlog is
   * read this way and does not end the batch.
   *
   * The records in the queue of a thread with cached events are newer than those, so only the
   * threads with nothing cached are looked at. The first call of a batch looks at every thread.
   * After it, only the valid threads with empty queues, the threads that register and the thread
   * whose cached events ran out are looked at, so that the cost of an event does not grow with
   * the number of threads. A read takes time, in which one of these threads can log a record
   * older than those that are cached, so they are looked at again after a read, until a pass
   * finds that none has logged.
   *
   * The first record of a queue that waits for the grace period is newer than the cutoff of the
   * read, and the records after it are newer still. The batch then goes on with the events up to
   * the lowest such cutoff, see _batch_timestamp_limit.
   *
   * Threads that keep starting to log, each with a record or an MDC value that is slow to format,
   * could keep these reads going for as long as they do. A batch that has read as many queues as
   * it may write events ends instead, and the next poll reads the queues.
   * @param apply_grace_period false to read the records that are still within
   * log_timestamp_ordering_grace_period as well
   * @return true to end the batch, when a queue keeps a record that could not be read, e.g. after
   * an allocation failure, or when the batch has no reads left
   */
  QUILL_ATTRIBUTE_HOT bool has_pending_events_for_caching_when_transit_event_buffer_empty(bool apply_grace_period)
  {
    BatchReads reads;
    reads.apply_grace_period = apply_grace_period;

    if (_batch_full_check_needed)
    {
      _batch_full_check_needed = false;
      _batch_idle_thread_contexts.clear();
      _batch_drained_thread_context = nullptr;

      _update_active_thread_contexts_cache();
      _new_thread_contexts.clear();

      for (ThreadContext* thread_context : _active_thread_contexts_cache)
      {
        if (!_batch_add_thread_context(*thread_context, reads))
        {
          return true;
        }
      }
    }
    else if (_batch_drained_thread_context)
    {
      ThreadContext* const drained = _batch_drained_thread_context;
      _batch_drained_thread_context = nullptr;

      if (!_batch_add_thread_context(*drained, reads))
      {
        return true;
      }
    }

    // A thread that starts logging during the batch is read here, so a backlog, e.g. after a slow
    // sink, is written while new threads keep starting to log. The backend still does work per
    // thread context: before each event it scans the contexts with cached events for the lowest
    // timestamp, and it lists all the contexts again when a thread registers. So one backend
    // thread keeps up with a reasonable number of short-lived logging threads, but not with many
    // thousands of new ones per second; the limit depends on the host. Supporting that would need
    // a min-heap of the contexts with cached events, keyed by the timestamp of their front event,
    // and a context list that new contexts are appended to. Applications that start that many
    // threads should log from a thread pool
    do
    {
      reads.look_again = false;

      if (QUILL_UNLIKELY(_thread_context_manager.has_new_thread_context()))
      {
        _update_active_thread_contexts_cache();
        reads.look_again = true;

        for (ThreadContext* thread_context : _new_thread_contexts)
        {
          if (!_batch_add_thread_context(*thread_context, reads))
          {
            return true;
          }
        }

        _new_thread_contexts.clear();
      }

      // From the back, so that a thread that is watched again after its read is not looked at
      // again in the same pass
      for (size_t i = _batch_idle_thread_contexts.size(); i != 0; --i)
      {
        ThreadContext* const thread_context = _batch_idle_thread_contexts[i - 1];

        if (_is_queue_empty(*thread_context))
        {
          continue;
        }

        // The thread logged. It is watched again if it still has nothing cached after the read
        _batch_idle_thread_contexts[i - 1] = _batch_idle_thread_contexts.back();
        _batch_idle_thread_contexts.pop_back();

        if (!_batch_add_thread_context(*thread_context, reads))
        {
          return true;
        }
      }
    } while (reads.look_again);

    return false;
  }

  /**
   * Accounts for a thread context in the current batch. A thread with cached events is skipped,
   * one with records in its queue is read, and a valid one with an empty queue is watched. An
   * exited thread with an empty queue cannot get records any more.
   * @return false when its queue keeps a record that could not be read, or that the batch has no
   * reads left for
   */
  QUILL_NODISCARD bool _batch_add_thread_context(ThreadContext& thread_context, BatchReads& reads)
  {
    QUILL_ASSERT(thread_context._transit_event_buffer,
                 "transit_event_buffer is nullptr in BackendWorker::_batch_add_thread_context()");

    if (!thread_context._transit_event_buffer->empty())
    {
      return true;
    }

    // Read before the queue: a thread is invalidated after its last record is in its queue, so
    // an invalid thread with an empty queue cannot log any more
    bool const is_valid = thread_context.is_valid();

    if (!_is_queue_empty(thread_context))
    {
      if (_batch_reads_left == 0)
      {
        // Its records can be older than the next event, which is written after the next poll
        // reads them
        return false;
      }

      if (!reads.cutoffs_sampled)
      {
        auto const [ts_now, steady_ts_now] = _grace_period_cutoffs(reads.apply_grace_period);
        reads.ts_now = ts_now;
        reads.steady_ts_now = steady_ts_now;
        reads.cutoffs_sampled = true;
      }

      reads.look_again = true;
      bool head_deferred{false};
      size_t const bytes_read_before = _queue_bytes_read(thread_context);

      size_t const cached_transit_events_count = thread_context.has_unbounded_queue_type()
        ? _read_and_decode_frontend_queue(thread_context.get_spsc_queue_union().unbounded_spsc_queue,
                                          &thread_context, reads.ts_now, reads.steady_ts_now, head_deferred)
        : _read_and_decode_frontend_queue(thread_context.get_spsc_queue_union().bounded_spsc_queue,
                                          &thread_context, reads.ts_now, reads.steady_ts_now, head_deferred);

      // A read that takes records formats them, also MDC events, which are not cached. A record
      // that waits for the grace period at once stays in the queue, and the read is not counted
      if (_queue_bytes_read(thread_context) != bytes_read_before)
      {
        --_batch_reads_left;
      }

      if (head_deferred)
      {
        // The records left in its queue are newer than the cutoff, also when the read cached some
        // before them, so the events up to the cutoff are written first
        _batch_timestamp_limit = (std::min)(_batch_timestamp_limit, reads.ts_now);
      }

      if (cached_transit_events_count != 0)
      {
        _thread_contexts_with_cached_transit_events.push_back(&thread_context);
        return true;
      }

      if (head_deferred)
      {
        // Not watched, as its queue is not empty. The next poll reads it again
        return true;
      }

      // Nothing was cached. Unless the queue held only MDC events, its first record failed to be
      // read
      if (!_is_queue_empty(thread_context))
      {
        return false;
      }
    }

    if (is_valid)
    {
      _batch_idle_thread_contexts.push_back(&thread_context);
    }

    return true;
  }

  QUILL_NODISCARD static bool _is_queue_empty(ThreadContext& thread_context) noexcept
  {
    return thread_context.has_unbounded_queue_type()
      ? thread_context.get_spsc_queue_union().unbounded_spsc_queue.empty()
      : thread_context.get_spsc_queue_union().bounded_spsc_queue.empty();
  }

  /** @return the bytes that were read from the queue of the thread so far, a count that wraps */
  QUILL_NODISCARD static size_t _queue_bytes_read(ThreadContext const& thread_context) noexcept
  {
    return thread_context.has_unbounded_queue_type()
      ? thread_context.get_spsc_queue_union().unbounded_spsc_queue.bytes_read()
      : thread_context.get_spsc_queue_union().bounded_spsc_queue.bytes_read();
  }

  /**
   * Processes the cached transit event with the minimum timestamp
   * @param max_timestamp the newest timestamp that can be processed, see _batch_timestamp_limit
   * @return false when there is no cached event, or when the oldest is newer than max_timestamp
   */
  QUILL_ATTRIBUTE_HOT bool _process_lowest_timestamp_transit_event(
    uint64_t max_timestamp = (std::numeric_limits<uint64_t>::max)())
  {
    if (_thread_contexts_with_cached_transit_events.empty())
    {
      // all transit event buffers are empty
      return false;
    }

    // Get the lowest timestamp. Only the threads with cached events are compared, so that the
    // cost of an event does not grow with the number of the threads that are not logging
    size_t lowest_timestamp_index{0};
    uint64_t min_ts{_thread_contexts_with_cached_transit_events[0]->_transit_event_buffer->front()->timestamp};

    for (size_t i = 1; i < _thread_contexts_with_cached_transit_events.size(); ++i)
    {
      uint64_t const timestamp =
        _thread_contexts_with_cached_transit_events[i]->_transit_event_buffer->front()->timestamp;

      if (min_ts > timestamp)
      {
        min_ts = timestamp;
        lowest_timestamp_index = i;
      }
    }

    if (min_ts > max_timestamp)
    {
      return false;
    }

    ThreadContext* thread_context = _thread_contexts_with_cached_transit_events[lowest_timestamp_index];
    TransitEvent* transit_event = thread_context->_transit_event_buffer->front();
    QUILL_ASSERT(
      transit_event,
      "transit_event is nullptr in BackendWorker::_process_lowest_timestamp_transit_event() for a "
      "thread context of _thread_contexts_with_cached_transit_events");

    // The event that follows is usually processed next. Its named arguments, its MDC and the
    // metadata of a macro-free record are in allocations of their own, anywhere in memory, and
    // with thousands of events buffered reading them is a cache miss, so start loading them
    // while this event is formatted and written. An event without them has nothing to load: the
    // metadata of a logging macro is static, and its message follows this one in memory.
    TransitEvent const* const next_event = thread_context->_transit_event_buffer->after_front();
    if (next_event && next_event->extra_data)
    {
      prefetch_cache_line(reinterpret_cast<char const*>(next_event->extra_data.get()));
      prefetch_cache_line(reinterpret_cast<char const*>(next_event->macro_metadata));
    }

    std::atomic<bool>* flush_flag{nullptr};

    _run_guarded([&]() { _process_transit_event(*thread_context, *transit_event, flush_flag); });

    // Finally, clean up any remaining fields in the transit event
    if (transit_event->extra_data)
    {
      // Keep the string capacities owned by pooled transit slots so structured logging does not
      // allocate the same named fields again when the slot is reused.
      for (auto& [name, value] : transit_event->extra_data->named_args)
      {
        name.clear();
        value.clear();
      }
      transit_event->extra_data->mdc.clear();
    }

    // Note: event_payload is reset only in the Flush and Metric branches of _process_transit_event
    // where it is actually populated, rather than unconditionally here. This keeps the common
    // Log path free of an extra variant assignment.

    thread_context->_transit_event_buffer->pop_front();

    if (QUILL_UNLIKELY(thread_context->_transit_event_buffer->empty()))
    {
      _thread_contexts_with_cached_transit_events.erase(_thread_contexts_with_cached_transit_events.begin() +
                                                        static_cast<std::ptrdiff_t>(lowest_timestamp_index));

      // Records still in its queue can be older than the next cached event
      _batch_drained_thread_context = thread_context;
    }

    if (flush_flag)
    {
      // Process the second part of the flush event after it's been removed from the buffer,
      // ensuring that we are no longer interacting with the thread_context or transit_event.

      // This is particularly important for handling cases when Quill is used as a DLL on Windows.
      // If `FreeLibrary` is called, the backend thread may attempt to access an invalidated
      // `ThreadContext`, which can lead to a crash due to invalid memory access.
      //
      // To prevent this, whenever we receive a Flush event, we clean up any invalidated thread
      // contexts before notifying the caller. This ensures that the `flush_log()` an application
      // calls before `FreeLibrary` leaves no `ThreadContext` of an exited thread behind. It must
      // not be called from `DllMain`: when the process exits, the backend thread was already
      // terminated by then and the call waits forever.
      // Guarded, so that the caller is released also when the cleanup fails.
      _run_guarded([&]() { _cleanup_invalidated_thread_contexts(); });

      // The cleanup can remove contexts that a batch refers to
      _batch_full_check_needed = true;
      _batch_drained_thread_context = nullptr;

      // Now it’s safe to notify the caller to continue execution.
      flush_flag->store(true);
    }

    return true;
  }

  /**
   * Process a single transit event
   */
  QUILL_ATTRIBUTE_HOT void _process_transit_event(ThreadContext const& thread_context,
                                                  TransitEvent& transit_event, std::atomic<bool>*& flush_flag)
  {
    // If backend_process(...) throws we want to skip this event and move to the next, so we catch
    // the error here instead of catching it in the parent try/catch block of main_loop
    if (transit_event.macro_metadata->event() == MacroMetadata::Event::Log)
    {
      if (transit_event.log_level() != LogLevel::Backtrace)
      {
        _check_output_timestamp_order(transit_event);
        _dispatch_transit_event_to_sinks(transit_event, thread_context._thread_id, thread_context._thread_name);

        // We also need to check the severity of the log message here against the backtrace
        // Check if we should also flush the backtrace messages:
        // After we forwarded the message we will check the severity of this message for this logger
        // If the severity of the message is higher than the backtrace flush severity we will also
        // flush the backtrace of the logger
        if (QUILL_UNLIKELY(transit_event.log_level() >=
                           transit_event.logger_base->_backtrace_flush_level.load(std::memory_order_relaxed)))
        {
          if (transit_event.logger_base->_backtrace_storage)
          {
            transit_event.logger_base->_backtrace_storage->process(
              [this](TransitEvent const& te, std::string const& thread_id, std::string const& thread_name)
              { _dispatch_transit_event_to_sinks(te, thread_id, thread_name); });
          }
        }
      }
      else
      {
        if (transit_event.logger_base->_backtrace_storage)
        {
          // this is a backtrace log and we will store the transit event
          // the storage keeps a copy of transit_event and not the existing
          // the transit events are reused
          transit_event.logger_base->_backtrace_storage->store(
            transit_event, thread_context.thread_id(), thread_context.thread_name());
        }
        else
        {
          _notify_error(
            std::string{"logger->init_backtrace(...) needs to be called first before "
                        "using LOG_BACKTRACE(...)."});
        }
      }
    }
    else if (transit_event.macro_metadata->event() == MacroMetadata::Event::Binary)
    {
      _check_output_timestamp_order(transit_event);
      _write_binary_record(transit_event, thread_context.thread_id(), thread_context.thread_name());
    }
    else if (transit_event.macro_metadata->event() == MacroMetadata::Event::InitBacktrace)
    {
      // we can just convert the capacity back to int here and use it
      if (!transit_event.logger_base->_backtrace_storage)
      {
        // Lazy BacktraceStorage creation
        transit_event.logger_base->_backtrace_storage = std::make_shared<BacktraceStorage>();
      }

      transit_event.logger_base->_backtrace_storage->set_capacity(
        static_cast<uint32_t>(std::stoul(std::string{transit_event.formatted_msg})));
    }
    else if (transit_event.macro_metadata->event() == MacroMetadata::Event::FlushBacktrace)
    {
      if (transit_event.logger_base->_backtrace_storage)
      {
        // process all records in backtrace for this logger and log them
        transit_event.logger_base->_backtrace_storage->process(
          [this](TransitEvent const& te, std::string const& thread_id, std::string const& thread_name)
          { _dispatch_transit_event_to_sinks(te, thread_id, thread_name); });
      }
    }
    else if (transit_event.macro_metadata->event() == MacroMetadata::Event::Flush)
    {
      // This is a flush event, so we capture the flush flag to notify the caller after processing.
      // Capture it before flushing because growing _active_sinks_cache can throw. The parent
      // catches that error and removes this event, so it must still be able to release the caller.
      flush_flag = transit_event.flush_flag();

      // Reset the flush flag as TransitEvents are re-used, preventing incorrect flag reuse.
      transit_event.reset_payload();

      // The sinks of a logger that waits to be removed can hold records that were written
      // before the removal, so an explicit flush includes them
      _flush_and_run_active_sinks(false, std::chrono::milliseconds{0}, SinkFlushReason::Explicit, true);

      // We defer notifying the caller until after this function completes.
    }
    else if (transit_event.macro_metadata->event() == MacroMetadata::Event::Metric)
    {
      _check_output_timestamp_order(transit_event);
      _write_metric_sample(transit_event, thread_context.thread_id(), thread_context.thread_name());

      // Reset the payload as TransitEvents are re-used, so a later reuse of this slot starts
      // from a clean variant state instead of still carrying the metric value.
      transit_event.reset_payload();
    }
    else
    {
      QUILL_ASSERT(transit_event.macro_metadata->event() == MacroMetadata::Event::LoggerRemovalRequest,
                   "Unexpected transit event type in BackendWorker::_process_transit_event()");
      // LoggerRemovalRequest is handled when the removal flag map is populated. It has no sink
      // dispatch work of its own.
    }
  }

  /** Checks regular output records after selection, leaving the transit buffers in timestamp order. */
  QUILL_ATTRIBUTE_HOT void _check_output_timestamp_order(TransitEvent& transit_event)
  {
    // A simulation can use an arbitrary epoch while another logger in the same process uses wall
    // time, so the timestamps of custom epoch clocks are not compared with the other ones. Custom
    // wall clocks use the normal timeline.
    auto const* user_clock = transit_event.logger_base->_user_clock;
    bool const has_custom_epoch_clock =
      user_clock && (user_clock->timestamp_type() == TimestampType::EpochNanoseconds);

    if (_options.ensure_monotonic_output_timestamps)
    {
      uint64_t& last_output_timestamp =
        has_custom_epoch_clock ? _last_custom_clock_output_timestamp : _last_output_timestamp;

      if (QUILL_UNLIKELY(transit_event.timestamp < last_output_timestamp))
      {
        transit_event.timestamp = (last_output_timestamp == (std::numeric_limits<uint64_t>::max)())
          ? last_output_timestamp
          : last_output_timestamp + 1;
      }

      last_output_timestamp = transit_event.timestamp;
      return;
    }

    // Only compare clocks subject to the grace period.
    if ((_advised_grace_period_us == 0) || has_custom_epoch_clock)
    {
      return;
    }

    if (QUILL_UNLIKELY(transit_event.timestamp < _last_output_timestamp))
    {
      _report_out_of_order_timestamp(_last_output_timestamp - transit_event.timestamp);
      return;
    }

    _last_output_timestamp = transit_event.timestamp;
  }

  QUILL_NOINLINE QUILL_ATTRIBUTE_COLD void _report_out_of_order_timestamp(uint64_t late_ns)
  {
    uint64_t const late_us = late_ns / 1'000u;
    uint64_t const needed_grace_period_us =
      static_cast<uint64_t>(_options.log_timestamp_ordering_grace_period.count()) + late_us;

    if (needed_grace_period_us <= _advised_grace_period_us)
    {
      return;
    }

    // Round up to one significant digit, e.g. 576 to 600, so that the advice changes rarely
    uint64_t magnitude{1};

    while ((needed_grace_period_us / magnitude) >= 10u)
    {
      magnitude *= 10u;
    }

    _advised_grace_period_us = ((needed_grace_period_us + magnitude - 1u) / magnitude) * magnitude;

    _notify_error(fmtquill::format(
      "{} Quill WARNING: A record is {} us out of timestamp order. For delayed publishers, "
      "consider increasing BackendOptions::log_timestamp_ordering_grace_period to at least {} us.",
      _get_local_time_str(), late_us, _advised_grace_period_us));
  }

  /**
   * Dispatches a transit event
   */
  QUILL_ATTRIBUTE_HOT void _dispatch_transit_event_to_sinks(TransitEvent const& transit_event,
                                                            std::string const& thread_id,
                                                            std::string const& thread_name)
  {
    // First check to see if we should init the pattern formatter on a new Logger
    // Look up to see if we have the formatter and if not create it
    if (QUILL_UNLIKELY(!transit_event.logger_base->_pattern_formatter))
    {
      // Search for an existing pattern_formatter in each logger
      _logger_manager.for_each_logger(
        [&transit_event](LoggerBase* logger)
        {
          if (logger->_pattern_formatter &&
              (logger->_pattern_formatter->get_options() == transit_event.logger_base->_pattern_formatter_options))
          {
            // hold a copy of the shared_ptr of the same formatter
            transit_event.logger_base->_pattern_formatter = logger->_pattern_formatter;
            return true;
          }

          return false;
        });

      if (!transit_event.logger_base->_pattern_formatter)
      {
        // Didn't find an existing formatter  need to create a new pattern formatter
        transit_event.logger_base->_pattern_formatter =
          std::make_shared<PatternFormatter>(transit_event.logger_base->_pattern_formatter_options);
        _notify_pattern_formatter_warning(*transit_event.logger_base->_pattern_formatter);
      }
    }

    QUILL_ASSERT(transit_event.logger_base->_pattern_formatter,
                 "pattern_formatter is nullptr in BackendWorker::_process_transit_event(), should "
                 "have been created earlier");

    // Fill the reused record; only log_statement differs per sink. A local record would be
    // zero-filled first on every call, and copying string views passed in registers into it went
    // through the stack and stalled on store forwarding.
    LogRecord& record = _log_record;
    record.log_metadata = transit_event.macro_metadata;
    record.log_timestamp = transit_event.timestamp;
    record.thread_id = thread_id;
    record.thread_name = thread_name;
    record.process_id = _process_id;
    record.logger_name = transit_event.logger_base->_logger_name;
    record.log_level = transit_event.log_level();
    record.log_level_description = log_level_to_string(
      record.log_level, _options.log_level_descriptions.data(), _options.log_level_descriptions.size());
    record.log_level_short_code = log_level_to_string(
      record.log_level, _options.log_level_short_codes.data(), _options.log_level_short_codes.size());
    record.named_args = transit_event.get_named_args();
    record.log_message = transit_event.formatted_msg;
    record.mdc = transit_event.mdc();

    _write_log_statement(*transit_event.logger_base, record);
  }

  /**
   * Forwards a decoded metric sample to each sink associated with the logger.
   */
  QUILL_ATTRIBUTE_HOT void _write_metric_sample(TransitEvent const& transit_event,
                                                std::string_view thread_id, std::string_view thread_name)
  {
    QUILL_ASSERT(
      transit_event.macro_metadata,
      "transit_event.macro_metadata is nullptr in BackendWorker::_write_metric_sample()");
    QUILL_ASSERT(transit_event.macro_metadata->event() == MacroMetadata::Event::Metric,
                 "Unexpected transit event type in BackendWorker::_write_metric_sample()");

    // MacroMetadata is the first non-virtual base of MetricMetadata so static_cast is well-defined
    // here. The Event::Metric check above guarantees the dynamic type.
    auto const* metric_metadata = static_cast<MetricMetadata const*>(transit_event.macro_metadata);
    double const metric_value = transit_event.metric_value();

    for (auto& sink : transit_event.logger_base->_sinks)
    {
      _run_guarded(
        [&]()
        {
          sink->write_metric(MetricRecord{metric_metadata, transit_event.timestamp, thread_id, thread_name,
                                          _process_id, transit_event.logger_base->_logger_name, metric_value});
        });
    }
  }

  /**
   * Forwards the bytes of a binary record to each sink associated with the logger. They are not
   * formatted, and the sink log level and filters do not apply to them.
   */
  QUILL_ATTRIBUTE_HOT void _write_binary_record(TransitEvent const& transit_event,
                                                std::string_view thread_id, std::string_view thread_name)
  {
    BinaryRecord const record{transit_event.macro_metadata,
                              transit_event.timestamp,
                              thread_id,
                              thread_name,
                              _process_id,
                              transit_event.logger_base->_logger_name,
                              reinterpret_cast<std::byte const*>(transit_event.formatted_msg.data()),
                              transit_event.formatted_msg.size()};

    for (auto& sink : transit_event.logger_base->_sinks)
    {
      _run_guarded([&]() { sink->write_binary(record); });
    }
  }

  /**
   * Formats and writes the log statement to each sink
   */
  QUILL_ATTRIBUTE_HOT void _write_log_statement(LoggerBase const& logger_base, LogRecord& record)
  {
    std::string_view default_log_statement;

    // Process each sink with the appropriate formatting and filtering
    for (auto& sink : logger_base._sinks)
    {
      if (QUILL_UNLIKELY(record.log_level < sink->_log_level.load(std::memory_order_relaxed)))
      {
        continue;
      }

      _run_guarded(
        [&]()
        {
          // Determine which formatted log to use
          if (!sink->_override_pattern_formatter_options)
          {
            if (default_log_statement.empty())
            {
              // Use the default formatted log statement, here by checking empty() we try to format
              // once even for multiple sinks
              default_log_statement = logger_base._pattern_formatter->format(record);
            }

            record.log_statement = default_log_statement;
          }
          else
          {
            // Sink has override_pattern_formatter_options, we do not include PatternFormatter
            // in the frontend fo this reason we init PatternFormatter here
            if (!sink->_override_pattern_formatter)
            {
              // Initialize override formatter if needed
              sink->_override_pattern_formatter =
                std::make_shared<PatternFormatter>(*sink->_override_pattern_formatter_options);
              _notify_pattern_formatter_warning(*sink->_override_pattern_formatter);
            }

            // Use the sink's override formatter
            record.log_statement = sink->_override_pattern_formatter->format(record);
          }

          // Apply filters now that we have the formatted log
          if (sink->_apply_all_user_filters(record))
          {
            // Forward the message using the computed log statement that passed the filter
            sink->write_log(record);
          }
        });
    }
  }

  /**
   * Check for dropped or blocked events
   * @param retiring_context check only this context before retirement, or all contexts when null
   */
  QUILL_ATTRIBUTE_HOT void _check_failure_counter(ThreadContext* retiring_context = nullptr)
  {
    std::function<void(std::string const&)> const& error_notifier = _options.error_notifier;

    if (!error_notifier)
    {
      return;
    }

    auto const notify_failures = [this, &error_notifier](ThreadContext* thread_context)
    {
      size_t const oversized_drop_cnt = thread_context->get_and_reset_oversized_drop_counter();

      if (QUILL_UNLIKELY(oversized_drop_cnt > 0))
      {
        _notify_error(
          error_notifier,
          fmtquill::format("{} Quill INFO: Could not allocate a larger queue and "
                           "dropped {} events too large for the current queue from "
                           "thread {}",
                           _get_local_time_str(), oversized_drop_cnt, thread_context->thread_id()));
      }

      size_t const failed_events_cnt = thread_context->get_and_reset_failure_counter();

      if (QUILL_UNLIKELY(failed_events_cnt > 0))
      {
        std::string const timestamp = _get_local_time_str();

        if (thread_context->has_dropping_queue())
        {
          if (thread_context->has_unbounded_queue_type())
          {
            _notify_error(error_notifier,
                          fmtquill::format("{} Quill INFO: Reached the maximum configured "
                                           "unbounded queue capacity, or could not allocate a "
                                           "larger queue, and dropped {} events from thread {}",
                                           timestamp, failed_events_cnt, thread_context->thread_id()));
          }
          else
          {
            _notify_error(error_notifier,
                          fmtquill::format("{} Quill INFO: Dropped {} events from thread {}",
                                           timestamp, failed_events_cnt, thread_context->thread_id()));
          }
        }
        else if (thread_context->has_blocking_queue())
        {
          if (thread_context->has_unbounded_queue_type())
          {
            _notify_error(
              error_notifier,
              fmtquill::format(
                "{} Quill INFO: Reached the maximum configured unbounded queue capacity, or could "
                "not allocate a larger queue, and experienced {} blocking occurrences on thread {}",
                timestamp, failed_events_cnt, thread_context->thread_id()));
          }
          else
          {
            _notify_error(
              error_notifier,
              fmtquill::format("{} Quill INFO: Experienced {} blocking occurrences on thread {}",
                               timestamp, failed_events_cnt, thread_context->thread_id()));
          }
        }
      }
    };

    if (retiring_context)
    {
      notify_failures(retiring_context);
    }
    else
    {
      for (ThreadContext* thread_context : _active_thread_contexts_cache)
      {
        notify_failures(thread_context);
      }
    }
  }

  /**
   * Helper function to read the unbounded queue and also report the allocation
   * @param frontend_queue queue
   * @param thread_context thread context
   * @return start position of read
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT std::byte* _read_unbounded_frontend_queue(UnboundedSPSCQueue& frontend_queue,
                                                                                ThreadContext* thread_context)
  {
    auto const read_result = frontend_queue.prepare_read();

    if (read_result.allocation)
    {
      if ((read_result.new_capacity < read_result.previous_capacity) && thread_context->_transit_event_buffer)
      {
        // The user explicitly requested to shrink the queue, indicating a preference for low memory
        // usage. To align with this intent, we also request shrinking the backend buffer.
        thread_context->_transit_event_buffer->request_shrink();
      }

      // When allocation_info has a value it means that the queue has re-allocated
      if (_options.error_notifier)
      {
        // we switched to a new here, and we also notify the user of the allocation via the
        // error_notifier
        _notify_error(
          fmtquill::format("{} Quill INFO: Allocated a new SPSC queue with a capacity of {} KiB "
                           "(previously {} KiB) from thread {}",
                           _get_local_time_str(), (read_result.new_capacity / 1024),
                           (read_result.previous_capacity / 1024), thread_context->thread_id()));
      }
    }

    return read_result.read_pos;
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool _check_frontend_queues_and_cached_transit_events_empty()
  {
    _update_active_thread_contexts_cache();

    bool all_empty{true};

    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      QUILL_ASSERT(thread_context->has_unbounded_queue_type() || thread_context->has_bounded_queue_type(),
                   "Invalid queue type in "
                   "BackendWorker::_check_frontend_queues_and_cached_transit_events_empty()");

      if (thread_context->has_unbounded_queue_type())
      {
        all_empty &= thread_context->get_spsc_queue_union().unbounded_spsc_queue.empty();
      }
      else if (thread_context->has_bounded_queue_type())
      {
        all_empty &= thread_context->get_spsc_queue_union().bounded_spsc_queue.empty();
      }

      QUILL_ASSERT(thread_context->_transit_event_buffer,
                   "transit_event_buffer is nullptr in "
                   "BackendWorker::_check_frontend_queues_and_cached_transit_events_empty(), "
                   "should be valid in _active_thread_contexts_cache");

      all_empty &= thread_context->_transit_event_buffer->empty();
    }

    return all_empty;
  }

  /**
   * Resyncs the rdtsc clock
   */
  QUILL_ATTRIBUTE_HOT void _resync_rdtsc_clock()
  {
    if (_rdtsc_clock.load(std::memory_order_relaxed))
    {
      // resync in rdtsc if we are not logging so that time_since_epoch() still works
      if (auto const now = std::chrono::steady_clock::now();
          (now - _last_rdtsc_resync_time) > _options.rdtsc_resync_interval)
      {
        // Record the attempt even when it fails, so a slow system clock is retried once per
        // interval rather than on every idle poll.
        _rdtsc_clock.load(std::memory_order_relaxed)->resync_when_idle();
        _last_rdtsc_resync_time = now;
      }
    }
  }

  /**
   * @param include_invalidated_loggers true to also flush the sinks that only loggers that wait
   * to be removed have
   */
  QUILL_ATTRIBUTE_HOT void _flush_and_run_active_sinks(bool run_periodic_tasks,
                                                       std::chrono::milliseconds sink_min_flush_interval,
                                                       SinkFlushReason flush_reason,
                                                       bool include_invalidated_loggers = false)
  {
    _update_active_sinks_cache();

    bool should_flush_sinks{false};
    std::chrono::steady_clock::time_point now;

    if (sink_min_flush_interval.count())
    {
      // conditional flush sinks
      now = std::chrono::steady_clock::now();
      if ((now - _last_sink_flush_time) > sink_min_flush_interval)
      {
        should_flush_sinks = true;
      }
    }
    else
    {
      // sink_min_flush_interval == 0 - always flush sinks
      should_flush_sinks = true;
    }

    for (ActiveSink const& active_sink : _active_sinks_cache)
    {
      if (!include_invalidated_loggers && !active_sink.has_valid_logger)
      {
        continue;
      }

      Sink* const sink = active_sink.sink;

      _run_guarded(
        [&]()
        {
          if (should_flush_sinks)
          {
            // If an exception is thrown, catch it here to prevent it from propagating
            // to the outer function. This prevents potential infinite loops caused by failing
            // flush operations.
            sink->flush_sink(flush_reason);
          }
        });

      if (run_periodic_tasks)
      {
        _run_guarded([&]() { sink->run_periodic_tasks(); });
      }
    }

    // Only update the timestamp after we actually attempted to flush
    if (should_flush_sinks && sink_min_flush_interval.count() && !_active_sinks_cache.empty())
    {
      _last_sink_flush_time = now;
    }
  }

  /**
   * Lists the sinks of the loggers again when a logger was created, invalidated or removed since
   * they were listed. A logger keeps its sinks for as long as it exists, so the list holds until
   * then.
   */
  QUILL_ATTRIBUTE_HOT void _update_active_sinks_cache()
  {
    // Read before the loggers: one that is created meanwhile then lists the sinks once more
    uint64_t const loggers_generation = _logger_manager.loggers_generation();

    if (QUILL_LIKELY(loggers_generation == _active_sinks_cache_generation))
    {
      return;
    }

    // The generation of the list is set last, so that a list that an allocation failure left
    // incomplete is built again by the next call
    _active_sinks_cache.clear();

    _logger_manager.for_each_logger(
      [this](LoggerBase* logger)
      {
        bool const is_valid_logger = logger->is_valid_logger();

        for (std::shared_ptr<Sink> const& sink : logger->_sinks)
        {
          Sink* logger_sink_ptr = sink.get();
          auto search_it = std::find_if(_active_sinks_cache.begin(), _active_sinks_cache.end(),
                                        [logger_sink_ptr](ActiveSink const& elem)
                                        {
                                          // no one else can remove the shared pointer as this is
                                          // only running on backend thread
                                          return elem.sink == logger_sink_ptr;
                                        });

          if (search_it == std::end(_active_sinks_cache))
          {
            _active_sinks_cache.push_back(ActiveSink{logger_sink_ptr, is_valid_logger});
          }
          else
          {
            search_it->has_valid_logger |= is_valid_logger;
          }
        }

        // return false to never end the loop early
        return false;
      });

    _active_sinks_cache_generation = loggers_generation;
  }

  /**
   * Reloads the thread contexts in our local cache.
   */
  QUILL_ATTRIBUTE_HOT void _update_active_thread_contexts_cache(bool force = false)
  {
    // Check if _thread_contexts has changed. This can happen only when a new thread context is added by any Logger
    if (QUILL_UNLIKELY(force || _thread_context_cache_refresh_pending ||
                       _thread_context_manager.new_thread_context_flag()))
    {
      // An allocation failure must leave discovery pending for the next poll.
      _thread_context_cache_refresh_pending = true;
      _active_thread_contexts_cache.clear();

      QUILL_TRY
      {
        // We do not skip invalidated && empty queue thread contexts as this is very rare,
        // so instead we just add them and expect them to be cleaned in the next iteration
        _thread_context_manager.for_each_thread_context(
          [this](ThreadContext* thread_context)
          { _active_thread_contexts_cache.push_back(thread_context); });

        // Room for every context, so that listing the ones with cached events, or the idle or new
        // ones of a batch, never allocates. A failure there would end the exit with the queued
        // records unwritten
        _thread_contexts_with_cached_transit_events.reserve(_active_thread_contexts_cache.size());
        _batch_idle_thread_contexts.reserve(_active_thread_contexts_cache.size());
        _new_thread_contexts.reserve(_new_thread_contexts.size() + _active_thread_contexts_cache.size());

        // Only the backend removes thread contexts, so they stay valid after the manager lock is
        // released. Allocate transit buffers outside it to avoid blocking registering threads.
        for (ThreadContext* thread_context : _active_thread_contexts_cache)
        {
          if (!thread_context->_transit_event_buffer)
          {
            // Lazy initialise the _transit_event_buffer for this thread_context
            thread_context->_transit_event_buffer =
              std::make_shared<TransitEventBuffer>(_options.transit_event_buffer_initial_capacity);

            // A batch in progress has not seen this thread yet
            _new_thread_contexts.push_back(thread_context);
          }
        }
      }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        // Every cached context must have a transit buffer, because the backend uses it without
        // checking. Drop the contexts still waiting for one; the pending refresh adds them back.
        _active_thread_contexts_cache.erase(
          std::remove_if(_active_thread_contexts_cache.begin(), _active_thread_contexts_cache.end(),
                         [](ThreadContext const* thread_context)
                         { return !thread_context->_transit_event_buffer; }),
          _active_thread_contexts_cache.end());

        throw;
      }
#endif

      _thread_context_cache_refresh_pending = false;
    }
  }

  /**
   * Looks into the _thread_context_cache and removes all thread contexts that are 1) invalidated
   * and 2) have an empty frontend queue and no cached transit events to process
   *
   * @note Only called by the backend thread
   */
  QUILL_ATTRIBUTE_HOT void _cleanup_invalidated_thread_contexts()
  {
    if (!_thread_context_manager.has_invalid_thread_context())
    {
      return;
    }

    auto find_invalid_and_empty_thread_context_callback = [](ThreadContext* thread_context)
    {
      // If the thread context is invalid it means the thread that created it has now died.
      // We also want to empty the queue from all LogRecords before removing the thread context
      if (!thread_context->is_valid())
      {
        QUILL_ASSERT(thread_context->has_unbounded_queue_type() || thread_context->has_bounded_queue_type(),
                     "Invalid queue type in BackendWorker::_update_active_thread_contexts_cache()");

        QUILL_ASSERT(thread_context->_transit_event_buffer,
                     "transit_event_buffer is nullptr in "
                     "BackendWorker::_update_active_thread_contexts_cache(), should be valid in "
                     "_active_thread_contexts_cache");

        // detect empty queue
        if (thread_context->has_unbounded_queue_type())
        {
          return thread_context->get_spsc_queue_union().unbounded_spsc_queue.empty() &&
            thread_context->_transit_event_buffer->empty();
        }

        if (thread_context->has_bounded_queue_type())
        {
          return thread_context->get_spsc_queue_union().bounded_spsc_queue.empty() &&
            thread_context->_transit_event_buffer->empty();
        }
      }

      return false;
    };

    // First we iterate our existing cache and we look for any invalidated contexts
    auto found_invalid_and_empty_thread_context =
      std::find_if(_active_thread_contexts_cache.begin(), _active_thread_contexts_cache.end(),
                   find_invalid_and_empty_thread_context_callback);

    while (QUILL_UNLIKELY(found_invalid_and_empty_thread_context != std::end(_active_thread_contexts_cache)))
    {
      // if we found anything then remove it - Here if we have more than one to remove we will
      // try to acquire the lock multiple times, but it should be fine as it is unlikely to have
      // that many to remove
      _check_failure_counter(*found_invalid_and_empty_thread_context);
      _thread_context_manager.remove_shared_invalidated_thread_context(*found_invalid_and_empty_thread_context);

      // We also need to remove it from _thread_context_cache, that is used only by the backend
      _active_thread_contexts_cache.erase(found_invalid_and_empty_thread_context);

      // And then look again
      found_invalid_and_empty_thread_context =
        std::find_if(_active_thread_contexts_cache.begin(), _active_thread_contexts_cache.end(),
                     find_invalid_and_empty_thread_context_callback);
    }
  }

  /**
   * Remembers the loggers that wait to be removed, and how much each thread has logged. A removed
   * logger is not used again, so the records that refer to these loggers are among the ones
   * logged so far, and the loggers can be removed when these records are processed. The threads
   * can keep logging in the meantime, which never leaves every queue empty at the same moment
   */
  QUILL_ATTRIBUTE_COLD void _start_logger_removal()
  {
    std::vector<LoggerBase const*> loggers_pending_removal;

    _logger_manager.for_each_logger(
      [&loggers_pending_removal](LoggerBase const* logger)
      {
        if (!logger->is_valid_logger())
        {
          loggers_pending_removal.push_back(logger);
        }

        return false;
      });

    std::sort(loggers_pending_removal.begin(), loggers_pending_removal.end());

    // After the loggers were looked at, for the queue of a thread that has just started
    _update_active_thread_contexts_cache();

    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      thread_context->_logger_removal_target = thread_context->has_unbounded_queue_type()
        ? thread_context->get_spsc_queue_union().unbounded_spsc_queue.bytes_written()
        : thread_context->get_spsc_queue_union().bounded_spsc_queue.bytes_written();
    }

    _logger_removal_reads_queues = true;
    _loggers_pending_removal.swap(loggers_pending_removal);
  }

  /**
   * @return true when the records that were logged before _start_logger_removal() are processed:
   * first they are read from the queues, and then the events that are cached by then are processed
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD bool _has_processed_records_before_logger_removal() noexcept
  {
    // The counts wrap around, and a count has reached its target when it is not behind it
    auto const has_reached = [](size_t count, size_t target)
    { return static_cast<std::ptrdiff_t>(count - target) >= 0; };

    if (_logger_removal_reads_queues)
    {
      for (ThreadContext const* thread_context : _active_thread_contexts_cache)
      {
        if (!has_reached(_queue_bytes_read(*thread_context), thread_context->_logger_removal_target))
        {
          return false;
        }
      }

      for (ThreadContext* thread_context : _active_thread_contexts_cache)
      {
        thread_context->_logger_removal_target = thread_context->_transit_event_buffer->popped_events() +
          thread_context->_transit_event_buffer->size();
      }

      _logger_removal_reads_queues = false;
    }

    for (ThreadContext const* thread_context : _active_thread_contexts_cache)
    {
      if (!has_reached(thread_context->_transit_event_buffer->popped_events(), thread_context->_logger_removal_target))
      {
        return false;
      }
    }

    return true;
  }

  /**
   * Cleans up any invalidated loggers
   */
  QUILL_ATTRIBUTE_HOT bool _cleanup_invalidated_loggers(bool sinks_already_flushed = false)
  {
    if (!_logger_manager.has_invalidated_loggers())
    {
      return false;
    }

    // Checked before taking the manager lock, as this runs on every poll
    if (!_check_frontend_queues_and_cached_transit_events_empty())
    {
      if (_loggers_pending_removal.empty())
      {
        _start_logger_removal();
      }

      if (!_has_processed_records_before_logger_removal())
      {
        // A record may still refer to the logger
        return false;
      }
    }

    {
      // The pointers must not be kept after the loggers are destroyed, also when this throws
      std::vector<LoggerBase const*> loggers_pending_removal;
      loggers_pending_removal.swap(_loggers_pending_removal);

      auto const loggers_to_destroy = _logger_manager.cleanup_invalidated_loggers(
        [this, &loggers_pending_removal](LoggerBase const* logger)
        {
          // The records of a logger that _start_logger_removal() has seen are processed. For
          // any other logger, recheck under the manager lock before detaching it
          return std::binary_search(loggers_pending_removal.begin(), loggers_pending_removal.end(), logger) ||
            _check_frontend_queues_and_cached_transit_events_empty();
        },
        _removed_loggers);

      if (!sinks_already_flushed)
      {
        // Flush after detaching: an error notifier may log without delaying removal again.
        for (auto const& logger : loggers_to_destroy)
        {
          for (auto const& sink : logger->_sinks)
          {
            _run_guarded([&]() { sink->flush_sink(SinkFlushReason::Explicit); });
          }
        }
      }
    }

    bool const removed_loggers = !_removed_loggers.empty();
    if (removed_loggers)
    {
      // if loggers were removed also check for sinks to remove
      // cleanup_unused_sinks is expensive and should be only called when it is needed
      _sink_manager.cleanup_unused_sinks();

      for (auto const& removed_logger_name : _removed_loggers)
      {
        // Notify the user if the blocking call was used
        auto search_it = _logger_removal_flags.find(removed_logger_name);
        if (search_it != _logger_removal_flags.end())
        {
          search_it->second->store(true);
          _logger_removal_flags.erase(search_it);
        }
      }

      _removed_loggers.clear();
    }

    return removed_loggers;
  }

  /**
   * Shrinks empty TransitEvent buffers. This is triggered only when the user explicitly
   * requests shrinking of the unbounded frontend queue to optimize memory usage.
   */
  QUILL_ATTRIBUTE_HOT void _try_shrink_empty_transit_event_buffers()
  {
    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      if (thread_context->_transit_event_buffer)
      {
        thread_context->_transit_event_buffer->try_shrink();
      }
    }
  }

  /** Formats the decoded argument at `index` on its own */
  QUILL_NODISCARD std::string _format_arg_as_string(int index) const
  {
    return fmtquill::vformat(
      "{}", fmtquill::basic_format_args<fmtquill::format_context>{_format_args_store.data() + index, 1});
  }

  void _apply_mdc_event(ThreadContext& thread_context, MacroMetadata::Event event,
                        FormatArgsDecoder format_args_decoder, std::byte*& read_pos)
  {
    if (event == MacroMetadata::Event::MdcSet)
    {
      format_args_decoder(read_pos, _format_args_store);

      QUILL_ASSERT((_format_args_store.size() % 2) == 0,
                   "MdcSet decoded argument count mismatch in BackendWorker::_apply_mdc_event()");

      if (!thread_context._backend_mdc_state)
      {
        thread_context._backend_mdc_state = std::make_shared<BackendMdcState>(_options.mdc_format_pattern);
      }

      BackendMdcState& mdc_state = *thread_context._backend_mdc_state;
      auto const field_count = static_cast<uint32_t>(_format_args_store.size() / 2);

      _mdc_fields.clear();
      _mdc_fields.reserve(field_count);

      QUILL_TRY
      {
        for (uint32_t i = 0; i < field_count; ++i)
        {
          int const key_index = static_cast<int>(i * 2u);
          _mdc_fields.emplace_back(_format_arg_as_string(key_index), _format_arg_as_string(key_index + 1));
        }
      }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH(std::exception const& e)
      {
        _notify_error(e.what());
        return;
      }
      QUILL_CATCH_ALL()
      {
        _notify_error(std::string{"Caught unhandled exception."});
        return;
      }
#endif

      for (auto const& [key, value] : _mdc_fields)
      {
        mdc_state.set(key, value);
      }

      _run_guarded([&]() { mdc_state.rebuild_formatted_mdc(); });
    }
    else if (event == MacroMetadata::Event::MdcErase)
    {
      format_args_decoder(read_pos, _format_args_store);

      QUILL_ASSERT(_format_args_store.size() >= 1,
                   "MdcErase decoded argument count mismatch in BackendWorker::_apply_mdc_event()");

      if (thread_context._backend_mdc_state)
      {
        _mdc_keys.clear();
        _mdc_keys.reserve(static_cast<size_t>(_format_args_store.size()));

        QUILL_TRY
        {
          for (int i = 0; i < _format_args_store.size(); ++i)
          {
            _mdc_keys.emplace_back(_format_arg_as_string(i));
          }
        }
#if !defined(QUILL_NO_EXCEPTIONS)
        QUILL_CATCH(std::exception const& e)
        {
          _notify_error(e.what());
          return;
        }
        QUILL_CATCH_ALL()
        {
          _notify_error(std::string{"Caught unhandled exception."});
          return;
        }
#endif

        for (std::string const& key : _mdc_keys)
        {
          thread_context._backend_mdc_state->erase(key);
        }

        if (thread_context._backend_mdc_state->empty())
        {
          thread_context._backend_mdc_state.reset();
        }
        else
        {
          _run_guarded([&]() { thread_context._backend_mdc_state->rebuild_formatted_mdc(); });
        }
      }
    }
    else if (event == MacroMetadata::Event::MdcClear)
    {
      thread_context._backend_mdc_state.reset();
    }
    else
    {
      QUILL_ASSERT(false, "Unexpected MDC event in BackendWorker::_apply_mdc_event()");
    }
  }

  void _set_transit_event_mdc(ThreadContext const& thread_context, TransitEvent* transit_event)
  {
    if (thread_context._backend_mdc_state)
    {
      std::string_view const mdc = thread_context._backend_mdc_state->formatted_mdc();
      transit_event->ensure_extra_data();
      transit_event->extra_data->mdc.assign(mdc.data(), mdc.size());
    }
  }

  /**
   * Formats each named-arg value individually using the corresponding argument tail.
   * @param value_buffer scratch buffer that each value is formatted into before it is copied into
   * its string, which keeps the capacity of both
   */
  static void _format_and_split_arguments(std::vector<std::pair<std::string, std::string>> const& orig_arg_names,
                                          std::vector<std::pair<std::string, std::string>>& named_args,
                                          DynamicFormatArgStore const& format_args_store,
                                          fmtquill::memory_buffer& value_buffer)
  {
    for (size_t i = 0; i < named_args.size(); ++i)
    {
      if (i >= static_cast<size_t>(format_args_store.size()))
      {
        break;
      }

      fmtquill::format_args const format_args{format_args_store.data() + static_cast<std::ptrdiff_t>(i),
                                              format_args_store.size() - static_cast<int>(i)};
      value_buffer.clear();

      // orig_arg_names[i].second stores the normalized format syntax, for example ":.2f" or ":{}".
      if ((i < orig_arg_names.size()) && !orig_arg_names[i].second.empty())
      {
        fmtquill::basic_memory_buffer<char, 64> field_format;
        field_format.push_back('{');
        append_to_buffer(field_format, orig_arg_names[i].second);
        field_format.push_back('}');

        fmtquill::detail::vformat_to(
          value_buffer, fmtquill::string_view{field_format.data(), field_format.size()}, format_args);
      }
      else
      {
        // What vformat_to() does for "{}"
        format_args.get(0).visit(fmtquill::detail::default_arg_formatter<char>{fmtquill::appender{value_buffer}});
      }

      named_args[i].second.assign(value_buffer.data(), value_buffer.size());
    }
  }

  /**
   * Formats the value of each named argument. The values are sanitized after the message is built
   * from them, see _sanitize_named_arg_values()
   * @return true if the message can be built from the values: each named argument has its value,
   * and no argument is formatted by a formatter of its own. Such a formatter can read the other
   * arguments through its format context, e.g. a precision, and a value is formatted without the
   * arguments before it.
   */
  bool _populate_formatted_named_args(TransitEvent* transit_event,
                                      std::vector<std::pair<std::string, std::string>> const& arg_names)
  {
    transit_event->ensure_extra_data();

    auto* named_args = &transit_event->extra_data->named_args;

    if (arg_names.empty())
    {
      named_args->clear();
      return false;
    }

    named_args->resize(arg_names.size());

    // We first populate the arg names in the transit buffer
    for (size_t i = 0; i < arg_names.size(); ++i)
    {
      (*named_args)[i].first = arg_names[i].first;
      (*named_args)[i].second.clear();
    }

    bool const is_rate_limited = transit_event->macro_metadata->is_rate_limited();
    QUILL_ASSERT(!is_rate_limited || (_format_args_store.size() > 0),
                 "A rate-limited log event must contain its occurrence count");
    size_t const user_arg_count =
      static_cast<size_t>(_format_args_store.size()) - static_cast<size_t>(is_rate_limited);

    for (size_t i = arg_names.size(); i < user_arg_count; ++i)
    {
      // we do not have a named_arg for the argument value here so we just append its index as a
      // placeholder, suffixed if a named argument already uses it, e.g. "{_1}" logged with two values
      named_args->push_back(std::pair<std::string, std::string>(
        make_unique_named_arg_key(*named_args, fmtquill::format("_{}", i)), std::string{}));
    }

    if (is_rate_limited)
    {
      named_args->push_back(
        std::pair<std::string, std::string>{make_unique_named_arg_key(arg_names, "occurred"), {}});
    }

    // Then populate all the values of each arg
    bool values_formatted{false};

    QUILL_TRY
    {
      _format_and_split_arguments(arg_names, *named_args, _format_args_store, _named_arg_value_buffer);
      values_formatted = true;
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(std::exception const&)
    {
      // The message is then formatted from the arguments, and _populate_formatted_log_message
      // reports an error of the log statement
    }
    QUILL_CATCH_ALL() { _notify_error(std::string{"Caught unhandled exception."}); }
#endif

    bool const has_all_values = values_formatted && (user_arg_count >= arg_names.size());
    return has_all_values && !_format_args_store.has_custom_type();
  }

  /** Sanitizes the values of the named arguments, as _populate_formatted_log_message does the message */
  void _sanitize_named_arg_values(TransitEvent* transit_event)
  {
    if (!_options.check_printable_char || !_format_args_store.has_string_related_type())
    {
      return;
    }

    for (auto& named_arg : transit_event->extra_data->named_args)
    {
      QUILL_TRY { sanitize_non_printable_chars(named_arg.second, _printable_chars); }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        // The sanitized value did not get its memory. It is left empty, like a value that fails
        // to format, rather than written with the characters it must not have
        named_arg.second.clear();
      }
#endif
    }
  }

  /**
   * @param transit_event the event of the message
   * @param formatted_msg the buffer that the message is written to
   * @param message_format the format string, with positional fields. It is passed as a pointer
   * and a length because the Microsoft x64 calling convention passes a 16-byte string view in
   * memory: the caller stores its two words, and fmt then copies them with one 16-byte load that
   * has to wait for both stores to complete. A pointer and a length are passed in registers.
   * @param message_format_size the length of message_format
   * @param named_args_template when not nullptr, the message is built from the values of the
   * event's named arguments instead of formatting the arguments again
   */
  QUILL_ATTRIBUTE_HOT void _populate_formatted_log_message(TransitEvent* transit_event,
                                                           fmtquill::detail::buffer<char>& formatted_msg,
                                                           char const* message_format, size_t message_format_size,
                                                           NamedArgsTemplate const* named_args_template)
  {
    formatted_msg.clear();

    bool const is_rate_limited = transit_event->macro_metadata->is_rate_limited();
    QUILL_ASSERT(!is_rate_limited || (_format_args_store.size() > 0),
                 "A rate-limited log event must contain its occurrence count");
    int const user_arg_count = _format_args_store.size() - static_cast<int>(is_rate_limited);

    QUILL_TRY
    {
      if (named_args_template)
      {
        named_args_template->build_from_values(formatted_msg, transit_event->extra_data->named_args);
      }
      else if (transit_event->macro_metadata->has_only_empty_fields())
      {
        // The metadata describes message_format: only the one of named args, which it does not
        // flag, is rewritten
        _format_empty_fields(formatted_msg, message_format, message_format_size, user_arg_count);
      }
      else
      {
        fmtquill::vformat_to(
          std::back_inserter(formatted_msg), fmtquill::string_view{message_format, message_format_size},
          fmtquill::basic_format_args<fmtquill::format_context>{_format_args_store.data(), user_arg_count});
      }

      if (_options.check_printable_char && _format_args_store.has_string_related_type())
      {
        sanitize_non_printable_chars(formatted_msg, _printable_chars);
      }

      if (is_rate_limited)
      {
        fmtquill::vformat_to(std::back_inserter(formatted_msg), " ({}x)",
                             fmtquill::basic_format_args<fmtquill::format_context>{
                               _format_args_store.data() + user_arg_count, 1});
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(std::exception const& e)
    {
      _set_format_error_message(transit_event, formatted_msg, e.what());
    }
    QUILL_CATCH_ALL()
    {
      _set_format_error_message(transit_event, formatted_msg, "Caught unhandled exception.");
    }
#endif
  }

  /**
   * Formats a message whose fields are all "{}" as vformat_to() does, without parsing the text
   * between them one byte at a time: each argument is formatted with the formatter of "{}". A
   * message with more fields than arguments reports the error of vformat_to()
   */
  void _format_empty_fields(fmtquill::detail::buffer<char>& formatted_msg, char const* message_format,
                            size_t message_format_size, int user_arg_count)
  {
    char const* text = message_format;
    char const* const end = message_format + message_format_size;
    int arg_index{0};

    while (true)
    {
      auto const* const field =
        static_cast<char const*>(std::memchr(text, '{', static_cast<size_t>(end - text)));

      if (!field)
      {
        append_to_buffer(formatted_msg, std::string_view{text, static_cast<size_t>(end - text)});
        return;
      }

      if (QUILL_UNLIKELY(arg_index == user_arg_count))
      {
        fmtquill::report_error("argument not found");
      }

      append_to_buffer(formatted_msg, std::string_view{text, static_cast<size_t>(field - text)});
      _format_args_store.data()[arg_index].visit(
        fmtquill::detail::default_arg_formatter<char>{fmtquill::appender{formatted_msg}});

      // Past the "{}" field
      ++arg_index;
      text = field + 2;
    }
  }

  /**
   * For a record whose formatting failed before its named arguments were all set: the transit
   * event can still hold the ones of an earlier record, which are not written with this one
   */
  QUILL_ATTRIBUTE_COLD static void _clear_named_args(TransitEvent* transit_event) noexcept
  {
    if (transit_event->extra_data)
    {
      transit_event->extra_data->named_args.clear();
    }
  }

  /**
   * Writes the error in place of the message of an event that could not be formatted, and reports
   * it. It does not throw: the text needs memory too, and without it the message is left empty.
   */
  QUILL_ATTRIBUTE_COLD void _set_format_error_message(TransitEvent const* transit_event,
                                                      fmtquill::detail::buffer<char>& formatted_msg,
                                                      char const* error_description)
  {
    formatted_msg.clear();

    QUILL_TRY
    {
      std::string const error =
        fmtquill::format(R"([Could not format log statement. message: "{}", location: "{}", error: "{}"])",
                         transit_event->macro_metadata->message_format(),
                         transit_event->macro_metadata->short_source_location(), error_description);

      formatted_msg.append(error.data(), error.data() + error.size());
      _notify_error(error);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL() {}
#endif
  }

  void _apply_runtime_metadata(std::byte*& read_pos, TransitEvent* transit_event)
  {
    if (transit_event->macro_metadata->event() == MacroMetadata::Event::LogWithStaticRuntimeMetadata)
    {
      StaticRuntimeMetadata meta;
      std::memcpy(&meta, read_pos, sizeof(meta));
      read_pos += sizeof(meta);

      LogLevel const log_level = transit_event->macro_metadata->log_level();
      TransitEvent::RuntimeMetadata& runtime_metadata = transit_event->ensure_runtime_metadata();
      runtime_metadata.set_static(meta, log_level);
      transit_event->macro_metadata = &runtime_metadata.macro_metadata;
      return;
    }

    char const* fmt;
    char const* file;
    char const* function;
    char const* tags;

    if (transit_event->macro_metadata->event() == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy)
    {
      fmt = Codec<char const*>::decode_arg(read_pos);
      file = Codec<char const*>::decode_arg(read_pos);
      function = Codec<char const*>::decode_arg(read_pos);
      tags = Codec<char const*>::decode_arg(read_pos);
    }
    else if (transit_event->macro_metadata->event() == MacroMetadata::Event::LogWithRuntimeMetadataShallowCopy)
    {
      fmt = static_cast<char const*>(Codec<void const*>::decode_arg(read_pos));
      file = static_cast<char const*>(Codec<void const*>::decode_arg(read_pos));
      function = static_cast<char const*>(Codec<void const*>::decode_arg(read_pos));
      tags = static_cast<char const*>(Codec<void const*>::decode_arg(read_pos));
    }
    else if (transit_event->macro_metadata->event() == MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy)
    {
      fmt = Codec<char const*>::decode_arg(read_pos);
      file = static_cast<char const*>(Codec<void const*>::decode_arg(read_pos));
      function = static_cast<char const*>(Codec<void const*>::decode_arg(read_pos));
      tags = Codec<char const*>::decode_arg(read_pos);
    }
    else
    {
      QUILL_THROW(
        QuillError{"Unexpected event type in _apply_runtime_metadata. This should never happen."});
    }

    auto const line = Codec<uint32_t>::decode_arg(read_pos);
    auto const log_level = Codec<LogLevel>::decode_arg(read_pos);

    TransitEvent::RuntimeMetadata& runtime_metadata = transit_event->ensure_runtime_metadata();
    runtime_metadata.set(file, line, function, tags, fmt, log_level);

    // point to the runtime metadata
    transit_event->macro_metadata = &runtime_metadata.macro_metadata;
  }

  /** @return true if `text` has a byte that is not printable */
  QUILL_NODISCARD static bool _contains_non_printable_char(std::string_view text,
                                                           PrintableChars const& printable_chars) noexcept
  {
    size_t pos = 0;

    if (printable_chars.printable_ascii)
    {
      // Check 8 bytes at a time. The high bit of a byte of `outside` is set for a byte below ' ' or
      // above '~', e.g. a new line. A borrow or a carry only comes from such a byte, so it cannot
      // hide one, and only words that contain one are looked up byte by byte.
      constexpr uint64_t ones{0x0101010101010101ull};
      constexpr uint64_t high_bits{0x8080808080808080ull};

      for (; (pos + sizeof(uint64_t)) <= text.size(); pos += sizeof(uint64_t))
      {
        uint64_t word;
        std::memcpy(&word, text.data() + pos, sizeof(word));

        uint64_t const outside = ((word - (ones * ' ')) & ~word) | (word + ones) | word;

        if (QUILL_UNLIKELY((outside & high_bits) != 0))
        {
          for (size_t i = pos; i < (pos + sizeof(uint64_t)); ++i)
          {
            if (!printable_chars.printable[static_cast<unsigned char>(text[i])])
            {
              return true;
            }
          }
        }
      }
    }

    for (; pos < text.size(); ++pos)
    {
      if (!printable_chars.printable[static_cast<unsigned char>(text[pos])])
      {
        return true;
      }
    }

    return false;
  }

  template <typename TFormattedMsg>
  static void sanitize_non_printable_chars(TFormattedMsg& formatted_msg, PrintableChars const& printable_chars)
  {
    if (!_contains_non_printable_char(std::string_view{formatted_msg.data(), formatted_msg.size()}, printable_chars))
    {
      return;
    }

    // in this rare event we will replace the non-printable chars with their hex values
    std::string const formatted_msg_copy = {formatted_msg.data(), formatted_msg.size()};
    formatted_msg.clear();

    for (char c : formatted_msg_copy)
    {
      if (printable_chars.printable[static_cast<unsigned char>(c)])
      {
        formatted_msg.push_back(c);
      }
      else
      {
        // convert non-printable character to hex
        unsigned char const byte = static_cast<unsigned char>(c);
        constexpr char hex[] = "0123456789ABCDEF";
        formatted_msg.push_back('\\');
        formatted_msg.push_back('x');
        formatted_msg.push_back(hex[(byte >> 4) & 0xF]);
        formatted_msg.push_back(hex[byte & 0xF]);
      }
    }
  }

private:
  friend class quill::ManualBackendWorker;

  /** Every queue record starts with four 64-bit words, see LoggerImpl::_encode_header() */
  static constexpr size_t header_size{4 * sizeof(uint64_t)};

  std::unique_ptr<RdtscClock> _rdtsc_clock_owner;
  std::unique_ptr<BackendWorkerLock> _backend_worker_lock;
  ThreadContextManager& _thread_context_manager = ThreadContextManager::instance();
  SinkManager& _sink_manager = SinkManager::instance();
  LoggerManager& _logger_manager = LoggerManager::instance();
  BackendOptions _options;
  PrintableChars _printable_chars; /**< check_printable_char() result per byte value */
  uint64_t _last_output_timestamp{0}; /**< Newest timestamp written, see _check_output_timestamp_order() */
  uint64_t _last_custom_clock_output_timestamp{0}; /**< The same for the loggers with a custom epoch clock */
  uint64_t _active_sinks_cache_generation{
    0}; /**< LoggerManager::loggers_generation() of _active_sinks_cache, 0 before it is built */
  uint64_t _advised_grace_period_us{0}; /**< Grace period of the last out-of-order notification */
  std::thread _worker_thread;

  DynamicFormatArgStore _format_args_store; /** Format args tmp storage as member to avoid reallocation */
  LogRecord _log_record; /** The record passed to the sinks, refilled for each log statement */
  NamedArgsTemplateCache _named_args_template_cache; /** Named-args format strings, rewritten once */
  std::vector<MetricLabel> _dynamic_metric_labels;   /** Runtime metric label scratch storage */
  std::vector<std::string> _removed_loggers; /** Even an empty vector causes an allocation on Windows */
  std::vector<LoggerBase const*> _loggers_pending_removal; /** Sorted. The loggers that are removed when the records logged before their removal are processed */
  std::vector<ThreadContext*> _active_thread_contexts_cache;
  std::vector<ThreadContext*> _thread_contexts_with_cached_transit_events; /** Subset of _active_thread_contexts_cache */
  std::vector<ThreadContext*> _batch_idle_thread_contexts; /** Valid threads with nothing cached or queued, looked at before each batch event */
  std::vector<ThreadContext*> _new_thread_contexts; /** Threads whose transit buffer was created since the last batch check */
  ThreadContext* _batch_drained_thread_context{nullptr}; /** Thread whose cached events ran out in the last batch event */
  // _batch_timestamp_limit is used only while a batch writes a backlog, when at least
  // transit_events_soft_limit events are cached or the last batch did not finish. A normal poll
  // writes one event and does not use it.
  // While a batch writes a backlog it also reads the queues again. When such a read leaves a record
  // waiting for its grace period, the batch writes nothing newer than that read's cutoff, since the
  // waiting record could be older. The limit is reset when the next batch starts. A normal poll
  // needs no limit: with a normal clock, a record that is still waiting is newer than any record
  // already read.
  // When the clock jumps backwards, the records already written are newer than the ones that
  // follow, so the order cannot be kept anyway, and custom epoch clocks keep their own time.
  // Keeping the limit across polls for them only made records wait as long as the clock jump.
  uint64_t _batch_timestamp_limit{(std::numeric_limits<uint64_t>::max)()}; /** The newest timestamp that the current batch writes, see above */
  size_t _batch_reads_left{0}; /** The queue reads that the current batch can still take records with */
  bool _batch_full_check_needed{true};
  bool _batch_interrupted{false}; /** The last batch ran out of its budget with events left to write */
  std::vector<ActiveSink> _active_sinks_cache; /** The sinks of the loggers, see _update_active_sinks_cache() **/
  std::vector<std::pair<std::string, std::string>> _mdc_fields; /** MDC set scratch storage */
  std::vector<std::string> _mdc_keys;                           /** MDC erase scratch storage */
  std::unordered_map<std::string, std::atomic<bool>*> _logger_removal_flags; /** Maps logger names to atomic flags used for synchronizing remove_logger_blocking(). */
  fmtquill::memory_buffer _named_arg_value_buffer; /** Each named-arg value is formatted here first */
  std::string _process_id;                         /** Id of the current running process **/
  std::string _last_error_notification;
  std::chrono::steady_clock::time_point _last_rdtsc_resync_time;
  std::chrono::steady_clock::time_point _last_sink_flush_time;
  std::chrono::steady_clock::time_point _next_error_notification_time{std::chrono::steady_clock::now()};
  std::atomic<uint32_t> _worker_thread_id{0};  /** cached backend worker thread id */
  std::atomic<bool> _is_worker_running{false}; /** The spawned backend thread status */
  std::atomic<bool> _has_worker_thread_exited{true}; /** Set to true when the backend thread completes its exit sequence */
  std::atomic<bool> _is_rdtsc_clock_config_valid{true}; /** Cached for concurrent clock conversions. */
  bool _thread_context_cache_refresh_pending{false};
  bool _draining_shutdown_diagnostics{false};
  bool _logger_removal_reads_queues{false}; /** See _has_processed_records_before_logger_removal() */

  alignas(QUILL_CACHE_LINE_ALIGNED) std::atomic<RdtscClock*> _rdtsc_clock{
    nullptr}; /** rdtsc clock if enabled, can be accessed by any thread **/
  alignas(QUILL_CACHE_LINE_ALIGNED) std::mutex _wake_up_mutex;
  std::condition_variable _wake_up_cv;
  bool _wake_up_flag{false};
};

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(pop)
#endif

} // namespace detail

QUILL_END_NAMESPACE
