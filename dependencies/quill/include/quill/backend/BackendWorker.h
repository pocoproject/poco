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
#include "quill/backend/ArgsEncoder.h"
#include "quill/backend/BackendMdcState.h"
#include "quill/backend/BackendOptions.h"
#include "quill/backend/BackendUtilities.h"
#include "quill/backend/BackendWorkerLock.h"
#include "quill/backend/BacktraceStorage.h"
#include "quill/backend/FrontendDefinitions.h"
#include "quill/backend/MessageFormat.h"
#include "quill/backend/NamedArgsFormat.h"
#include "quill/backend/NamedArgsTemplate.h"
#include "quill/backend/NamedArgsTemplateCache.h"
#include "quill/backend/PatternFormatter.h"
#include "quill/backend/RdtscClock.h"
#include "quill/backend/SignalHandlerFlush.h"
#include "quill/backend/ThreadUtilities.h"
#include "quill/backend/TransitEvent.h"
#include "quill/backend/TransitEventBuffer.h"

#include "quill/core/Attributes.h"
#include "quill/core/BoundedSPSCQueue.h"
#include "quill/core/BufferUtilities.h"
#include "quill/core/ByteScan.h"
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
#include "quill/core/PatternFormatterOptions.h"
#include "quill/core/QuillError.h"
#include "quill/core/SinkManager.h"
#include "quill/core/ThreadContextManager.h"
#include "quill/core/ThreadPrimitives.h"
#include "quill/core/TimeUtilities.h"
#include "quill/core/UnboundedSPSCQueue.h"
#include "quill/sinks/BinaryRecord.h"
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/MetricRecord.h"
#include "quill/sinks/Sink.h"

#include "quill/bundled/fmt/format.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <array>
  #include <atomic>
  #include <cerrno>
  #include <chrono>
  #include <condition_variable>
  #include <csignal>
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
  #include <type_traits>
  #include <unordered_map>
  #include <utility>
  #include <variant>
  #include <vector>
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
#else
  #include <signal.h>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT
class ManualBackendWorker; // Forward declaration
QUILL_END_EXPORT

namespace detail
{
/***/
QUILL_NODISCARD inline char const* get_signal_description(int32_t signal_number) noexcept
{
  switch (signal_number)
  {
  case SIGABRT:
    return "SIGABRT";
  case SIGFPE:
    return "SIGFPE";
  case SIGILL:
    return "SIGILL";
  case SIGINT:
    return "SIGINT";
  case SIGSEGV:
    return "SIGSEGV";
  case SIGTERM:
    return "SIGTERM";
#if defined(SIGBUS)
  case SIGBUS:
    return "SIGBUS";
#endif
#if defined(SIGHUP)
  case SIGHUP:
    return "SIGHUP";
#endif
#if defined(SIGQUIT)
  case SIGQUIT:
    return "SIGQUIT";
#endif
#if defined(SIGTRAP)
  case SIGTRAP:
    return "SIGTRAP";
#endif
#if defined(SIGPIPE)
  case SIGPIPE:
    return "SIGPIPE";
#endif
#if defined(SIGALRM)
  case SIGALRM:
    return "SIGALRM";
#endif
#if defined(SIGUSR1)
  case SIGUSR1:
    return "SIGUSR1";
#endif
#if defined(SIGUSR2)
  case SIGUSR2:
    return "SIGUSR2";
#endif
#if defined(SIGXCPU)
  case SIGXCPU:
    return "SIGXCPU";
#endif
#if defined(SIGXFSZ)
  case SIGXFSZ:
    return "SIGXFSZ";
#endif
#if defined(SIGVTALRM)
  case SIGVTALRM:
    return "SIGVTALRM";
#endif
#if defined(SIGPROF)
  case SIGPROF:
    return "SIGPROF";
#endif
  default:
    return "UNKNOWN";
  }
}

#if defined(_WIN32)
/***/
inline char const* get_error_message(DWORD ex_code)
{
  switch (ex_code)
  {
  case EXCEPTION_ACCESS_VIOLATION:
    return "EXCEPTION_ACCESS_VIOLATION";
  case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
  case EXCEPTION_BREAKPOINT:
    return "EXCEPTION_BREAKPOINT";
  case EXCEPTION_DATATYPE_MISALIGNMENT:
    return "EXCEPTION_DATATYPE_MISALIGNMENT";
  case EXCEPTION_FLT_DENORMAL_OPERAND:
    return "EXCEPTION_FLT_DENORMAL_OPERAND";
  case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
  case EXCEPTION_FLT_INEXACT_RESULT:
    return "EXCEPTION_FLT_INEXACT_RESULT";
  case EXCEPTION_FLT_INVALID_OPERATION:
    return "EXCEPTION_FLT_INVALID_OPERATION";
  case EXCEPTION_FLT_OVERFLOW:
    return "EXCEPTION_FLT_OVERFLOW";
  case EXCEPTION_FLT_STACK_CHECK:
    return "EXCEPTION_FLT_STACK_CHECK";
  case EXCEPTION_FLT_UNDERFLOW:
    return "EXCEPTION_FLT_UNDERFLOW";
  case EXCEPTION_ILLEGAL_INSTRUCTION:
    return "EXCEPTION_ILLEGAL_INSTRUCTION";
  case EXCEPTION_IN_PAGE_ERROR:
    return "EXCEPTION_IN_PAGE_ERROR";
  case EXCEPTION_INT_DIVIDE_BY_ZERO:
    return "EXCEPTION_INT_DIVIDE_BY_ZERO";
  case EXCEPTION_INT_OVERFLOW:
    return "EXCEPTION_INT_OVERFLOW";
  case EXCEPTION_INVALID_DISPOSITION:
    return "EXCEPTION_INVALID_DISPOSITION";
  case EXCEPTION_NONCONTINUABLE_EXCEPTION:
    return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
  case EXCEPTION_PRIV_INSTRUCTION:
    return "EXCEPTION_PRIV_INSTRUCTION";
  case EXCEPTION_SINGLE_STEP:
    return "EXCEPTION_SINGLE_STEP";
  case EXCEPTION_STACK_OVERFLOW:
    return "EXCEPTION_STACK_OVERFLOW";
  case 0xE06D7363: // the code of every C++ exception that MSVC throws
    return "Uncaught C++ exception";
  default:
    return "Unrecognized Exception";
  }
}
#endif

/** @return the metadata of a message that the backend thread writes for a handler */
QUILL_NODISCARD constexpr MacroMetadata signal_handler_message(char const* format, LogLevel level) noexcept
{
  return MacroMetadata{"SignalHandler:~", "", format, nullptr, level, MacroMetadata::Event::Log};
}

/** The messages that handlers wait for the backend thread to write, see flush_through_backend() */
struct SignalHandlerMessages
{
  QUILL_NODISCARD bool any() const noexcept
  {
    bool any_message{false};

    for (uint64_t const signal : signal_messages)
    {
      any_message = any_message || (signal != 0);
    }

#if defined(_WIN32)
    for (uint64_t const exception : exceptions)
    {
      any_message = any_message || (exception != 0);
    }

    any_message = any_message || (console_signal != 0);
#endif

    return any_message;
  }

  std::array<uint64_t, 4> signal_messages{};
#if defined(_WIN32)
  uint64_t console_signal{0};
  std::array<uint64_t, 4> exceptions{};
#endif
};

/**
 * @return the messages that handlers wait for. A handler stores its message before it requests
 * the flush, after the records of its thread. The backend thread writes this copy: the handler
 * can stop waiting, e.g. when the backend stops, and another one store its own message
 */
inline SignalHandlerMessages pending_signal_handler_messages() noexcept
{
  SignalHandlerFlushContext const& ctx = SignalHandlerFlushContext::instance();

  SignalHandlerMessages messages;
  for (size_t i = 0; i < messages.signal_messages.size(); ++i)
  {
    messages.signal_messages[i] = ctx.signal_messages[i].load(std::memory_order_acquire);
  }

#if defined(_WIN32)
  messages.console_signal = ctx.console_signal_message.load(std::memory_order_acquire);
  for (size_t i = 0; i < messages.exceptions.size(); ++i)
  {
    messages.exceptions[i] = ctx.exception_messages[i].load(std::memory_order_acquire);
  }
#endif

  return messages;
}

/** Called once `messages` are written, which frees their entries */
inline void clear_signal_handler_messages(SignalHandlerMessages const& messages) noexcept
{
  SignalHandlerFlushContext& ctx = SignalHandlerFlushContext::instance();

  for (size_t i = 0; i < messages.signal_messages.size(); ++i)
  {
    clear_signal_handler_message(ctx.signal_messages[i], messages.signal_messages[i]);
  }

#if defined(_WIN32)
  clear_signal_handler_message(ctx.console_signal_message, messages.console_signal);
  for (size_t i = 0; i < messages.exceptions.size(); ++i)
  {
    clear_signal_handler_message(ctx.exception_messages[i], messages.exceptions[i]);
  }
#endif
}

/**
 * Called on the backend thread while handlers wait in flush_through_backend(): passes each of
 * `messages` to `write`, with its metadata, the id of the thread that runs the handler and the
 * arguments of its format. The handlers themselves do not log.
 */
template <typename TWrite>
void write_signal_handler_messages(SignalHandlerMessages const& messages, TWrite&& write)
{
  for (uint64_t const signal_message : messages.signal_messages)
  {
    if (signal_message != 0)
    {
      static constexpr MacroMetadata received_signal{
        signal_handler_message("Received signal: {} (signum: {})", LogLevel::Info)};

      static constexpr MacroMetadata terminated_by_signal{signal_handler_message(
        "Program terminated unexpectedly due to signal: {} (signum: {})", LogLevel::Critical)};

      // See make_signal_message()
      int32_t const signal_number = static_cast<int32_t>((signal_message >> 32) & 0x7FFF'FFFFu);
      bool const terminates = (signal_message >> 63) != 0;
      uint32_t const thread_id = static_cast<uint32_t>(signal_message);
      char const* const signal_desc = get_signal_description(signal_number);

      write(received_signal, thread_id, signal_desc, signal_number);

      // SIGINT and SIGTERM request a shutdown, they are not a crash
      if (terminates && !(signal_number == SIGINT || signal_number == SIGTERM))
      {
        write(terminated_by_signal, thread_id, signal_desc, signal_number);
      }
    }
  }

#if defined(_WIN32)
  if (messages.console_signal != 0)
  {
    static constexpr MacroMetadata interrupted{
      signal_handler_message("Program interrupted by {} signal", LogLevel::Info)};

    write(interrupted, static_cast<uint32_t>(messages.console_signal), "Ctrl+C or Ctrl+Break");
  }

  for (uint64_t const exception : messages.exceptions)
  {
    if (exception != 0)
    {
      static constexpr MacroMetadata received_exception{
        signal_handler_message("Received exception: {} (Code: {})", LogLevel::Info)};

      static constexpr MacroMetadata terminated_by_exception{signal_handler_message(
        "Program terminated unexpectedly due to exception: {} (Code: {})", LogLevel::Critical)};

      // See flush_with_exception_message()
      DWORD const exception_code = static_cast<DWORD>(exception >> 32);
      uint32_t const thread_id = static_cast<uint32_t>(exception);

      write(received_exception, thread_id, get_error_message(exception_code), exception_code);
      write(terminated_by_exception, thread_id, get_error_message(exception_code), exception_code);
    }
  }
#endif
}

#if !defined(_WIN32)
/** Blocks `signal_numbers` on the calling thread, in addition to the signals it already blocks */
inline void block_signals(std::vector<int> const& signal_numbers) noexcept
{
  sigset_t signal_set;
  sigemptyset(&signal_set);

  for (int const signal_number : signal_numbers)
  {
    sigaddset(&signal_set, signal_number);
  }

  pthread_sigmask(SIG_BLOCK, &signal_set, nullptr);
}
#endif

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
    if (!is_writing_on_calling_thread())
    {
      stop();
    }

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
    // Clock conversions keep the last configuration check until the next backend start.
    if (QUILL_UNLIKELY(!_is_rdtsc_clock_config_valid.load(std::memory_order_relaxed)))
    {
      QUILL_THROW(
        QuillError{"Invalid config, When TSC clock is used BackendOptions::sleep_duration should "
                   "not be higher than BackendOptions::rdtsc_resync_interval"});
    }

    RdtscClock const* rdtsc_clock = _rdtsc_clock.load(std::memory_order_acquire);

    if (rdtsc_clock)
    {
      return rdtsc_clock->time_since_epoch_safe(rdtsc_value);
    }

    return synchronous_backend().load() ? RdtscClock::system_time_at(rdtsc_value) : 0;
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
   * @param options the options of the backend
   * @param run_backend called by each log call with BackendOptions::synchronous
   * @throws std::runtime_error, std::system_error on failures
   */
  QUILL_ATTRIBUTE_COLD void run(BackendOptions const& options, RunBackendFunction run_backend = nullptr)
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

    // After a fork() without a running backend, e.g. the second one of a daemon
    _update_thread_id();

    if (options.synchronous)
    {
      // No record waits for an older one of another thread, so a late one is not reported, and
      // there is no thread that sleeps, which would make the TSC clock of the backend invalid
      BackendOptions synchronous_options{options};
      synchronous_options.log_timestamp_ordering_grace_period = std::chrono::microseconds{0};
      synchronous_options.sleep_duration = std::chrono::nanoseconds{0};
      synchronous_options.evict_queue_from_cpu_cache = false;

      // Initialization can invoke callbacks
      BackendThreadScope const scope;
      _init(synchronous_options, true);
      _backend_worker_lock = std::move(backend_worker_lock);

      // Published as running last: a thread that waits for Backend::is_running() then finds its
      // first message written, and a signal handler on this thread does not wait for the start
      _set_synchronous(run_backend);
      _worker_thread_id.store(synchronous_backend_thread_id);
      _is_worker_running.store(true);
      return;
    }

    std::thread worker(
      [this, options]()
      {
#if !defined(_WIN32)
        // A signal sent to the process runs its handler on another thread, which can wait for
        // this one to write the queued records, see BackendOptions::blocked_signals
        block_signals(options.blocked_signals);
#endif

        // Initialization can invoke callbacks before the worker is published as running.
        LoggerBase::set_current_thread_is_backend_thread(true);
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

        // Only the automatic worker can be stopped by another thread during a poll.
        _interrupt_mdc_reads_on_stop = !_options.wait_for_queues_to_empty_before_exit;
        _is_worker_running.store(true);

        // Running
        while (QUILL_LIKELY(_is_worker_running.load(std::memory_order_relaxed)))
        {
          // main loop
          _run_guarded([&]() { _poll(); });

#if !defined(_WIN32)
          if (QUILL_UNLIKELY(_fork_state.load(std::memory_order_relaxed) == ForkState::PauseRequested))
          {
            _pause_until_forked();
          }
#endif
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
        _clear_backend_thread_flag();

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
      // There is no backend thread with BackendOptions::synchronous, or it was terminated externally
      // without completing its exit sequence. The latter can happen on Windows when Quill is used
      // inside a DLL.
      // Drain any remaining log messages on this thread, in the latter case as a best-effort fallback
      BackendThreadScope const scope;
      _set_synchronous(nullptr); // in the scope, or a signal handler on this thread waits forever
      std::lock_guard<std::mutex> const lock{_synchronous_mutex};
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
   * @return true with BackendOptions::synchronous in a sink, or in a signal handler that interrupts
   * the thread that writes
   */
  QUILL_NODISCARD bool is_writing_on_calling_thread() const noexcept
  {
    return _options.synchronous && LoggerBase::is_current_thread_backend_thread();
  }

  /**
   * With BackendOptions::synchronous, writes the queued records of every thread and flushes the
   * sinks on the calling thread
   * @param is_retry see LoggerBase::run_synchronous_backend()
   */
  void run_on_calling_thread(bool is_retry)
  {
    if (LoggerBase::is_current_thread_backend_thread())
    {
      // Called by a sink or a formatter that logs: the loop that called it writes the record
      return;
    }

    {
      // Marked before it takes the lock: a signal handler on this thread cannot wait for it
      BackendThreadScope const scope;
      std::unique_lock<std::mutex> const lock{_lock_synchronous_mutex()};

      // Another thread can have stopped the backend meanwhile, and started one with a thread
      if (lock && synchronous_backend().load())
      {
        _write_logged_records(is_retry);
      }
    }

#if !defined(_WIN32)
    _raise_deferred_signal();
#endif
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

#if !defined(_WIN32)
  /**
   * Called in fork() before the process is copied. Returns once the backend thread has written
   * the records logged so far, flushed the sinks and paused between two polls. The child process
   * then gets no record or file buffer that it would write a second time, and nothing that the
   * backend thread was changing.
   *
   * Waits for another thread for 5 seconds at most: it cannot pause e.g. while a sink waits for a
   * lock that the calling thread holds.
   */
  QUILL_ATTRIBUTE_COLD void pause_for_fork()
  {
    _fork_state.store(ForkState::PauseRequested, std::memory_order_release);

    if (_options.synchronous)
    {
      LoggerBase::set_current_thread_is_backend_thread(true);
    }
    else
    {
      notify();
    }

    auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    uint32_t attempt{0};

    while ((_fork_state.load(std::memory_order_acquire) != ForkState::Paused) &&
           (std::chrono::steady_clock::now() < deadline))
    {
      if (_options.synchronous && _synchronous_mutex.try_lock())
      {
        // No other thread runs the backend until _unlock_managers_after_fork()
        _write_logged_records();
        _fork_state.store(ForkState::Paused);
      }
      else
      {
        backoff_wait(attempt, 10'000);
      }
    }

    // So that no other thread is changing the loggers, sinks, queues or metrics when the process
    // is copied. No thread runs a sink or a callback with one of these locks
    _logger_manager._spinlock.lock();
    _sink_manager._spinlock.lock();
    _thread_context_manager._spinlock.lock();
    MetricManager::instance()._spinlock.lock();
  }

  /** Called in fork() in the parent process: the backend thread goes on */
  QUILL_ATTRIBUTE_COLD void resume_after_fork() noexcept
  {
    _unlock_managers_after_fork();
    _fork_state.store(ForkState::None, std::memory_order_release);
  }

  /**
   * Called in fork() in the child process, which has only the thread that forked. Leaves the
   * worker as before its first start, and of the queues only the one of that thread: the parent
   * writes what the others had logged and the stored backtraces, and reports what was dropped.
   */
  QUILL_ATTRIBUTE_COLD void reset_in_forked_child()
  {
    _unlock_managers_after_fork();

    // Of the threads that were creating a sink
    _sink_manager._pending_sink_ids.clear();

    std::vector<std::shared_ptr<ThreadContext>>& thread_contexts = _thread_context_manager._thread_contexts;
    thread_contexts.erase(std::remove_if(thread_contexts.begin(), thread_contexts.end(),
                                         [](std::shared_ptr<ThreadContext> const& thread_context)
                                         { return thread_context.get() != current_thread_context(); }),
                          thread_contexts.end());
    _thread_context_manager._invalid_thread_context_count.store(0);

    for (std::shared_ptr<ThreadContext> const& thread_context : thread_contexts)
    {
      (void)thread_context->get_and_reset_failure_counter();
      (void)thread_context->get_and_reset_oversized_drop_counter();
    }

    _update_thread_id();

    _set_synchronous(nullptr);
    LoggerBase::set_backend_running(false);
    _backend_worker_lock.reset();

    // These cannot be destroyed: the thread is not in this process to join it, and threads of the
    // parent can have been in notify()
    new (&_worker_thread) std::thread{};
    new (&_wake_up_mutex) std::mutex{};
    new (&_wake_up_cv) std::condition_variable{};
    _is_worker_running.store(false);

    // The thread can have been changing the rest if it did not pause
    if (_fork_state.load() == ForkState::Paused)
    {
      _logger_manager.for_each_logger(
        [](LoggerBase* logger)
        {
          if (logger->_backtrace_storage)
          {
            logger->_backtrace_storage->clear();
          }

          return false;
        });

      this->~BackendWorker();
    }

    new (this) BackendWorker{};
  }
#endif

private:
  enum class ForkState : uint8_t
  {
    None,
    PauseRequested,
    Paused
  };

#if !defined(_WIN32)
  /** Writes the records logged before fork(), flushes the sinks and pauses, see pause_for_fork() */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _pause_until_forked()
  {
    // Pairs with pause_for_fork(), so that the marks cover what its thread logged
    (void)_fork_state.load(std::memory_order_acquire);

    _run_guarded([this]() { _mark_logged_records(); });

    // The process goes on after the fork, so normal polls write the records: they keep the order
    // of the timestamps across the threads
    while (!_has_processed_marked_records())
    {
      _run_guarded([this]() { _poll(); });
    }

    _run_guarded(
      [this]()
      {
  #if defined(QUILL_NO_EXCEPTIONS)
        ErrorReceiverScope const error_receiver_scope{*this};
  #endif

        // The parent can end right after the fork, e.g. in daemon()
        _check_failure_counter();
        _flush_and_run_active_sinks(false, std::chrono::milliseconds{0}, SinkFlushReason::Explicit, true);
      });

    // Fails if the fork did not wait any longer and is over
    ForkState requested{ForkState::PauseRequested};
    _fork_state.compare_exchange_strong(requested, ForkState::Paused);

    while (_fork_state.load(std::memory_order_acquire) == ForkState::Paused)
    {
      sleep_for_ns(50'000);
    }
  }

  /***/
  QUILL_ATTRIBUTE_COLD void _unlock_managers_after_fork() noexcept
  {
    MetricManager::instance()._spinlock.unlock();
    _thread_context_manager._spinlock.unlock();
    _sink_manager._spinlock.unlock();
    _logger_manager._spinlock.unlock();

    if (_options.synchronous)
    {
      // Another thread still holds it when pause_for_fork() did not wait any longer
      if (_fork_state.load() == ForkState::Paused)
      {
        _synchronous_mutex.unlock();
      }

      _clear_backend_thread_flag();
    }
  }

  /** Runs the handler of the signal that interrupted this thread in the backend, see defer_signal() */
  void _raise_deferred_signal()
  {
    std::atomic<uint64_t>& deferred_signal = _signal_handler_flush_context.deferred_signal;
    uint64_t const signal = deferred_signal.load(std::memory_order_relaxed);

    // See make_signal_message()
    if (QUILL_UNLIKELY(signal != 0) && (static_cast<uint32_t>(signal) == get_thread_id()))
    {
      deferred_signal.store(0);
      std::raise(static_cast<int>(signal >> 32));
    }
  }
#endif

  /**
   * Marks the calling thread as the backend thread while it lives, and keeps its last error: the
   * program can still need that after a log call, e.g. to return the error that it has just logged
   */
  struct BackendThreadScope
  {
    BackendThreadScope() noexcept { LoggerBase::set_current_thread_is_backend_thread(true); }

    ~BackendThreadScope()
    {
      LoggerBase::set_current_thread_is_backend_thread(false);
      errno = saved_errno;
#if defined(_WIN32)
      ::SetLastError(saved_last_error);
#endif
    }

    BackendThreadScope(BackendThreadScope const&) = delete;
    BackendThreadScope& operator=(BackendThreadScope const&) = delete;

#if defined(_WIN32)
    DWORD const saved_last_error{::GetLastError()};
#endif
    int const saved_errno{errno};
  };

  /** For a thread that logged and then called fork(): it has another id in the child process */
  QUILL_ATTRIBUTE_COLD static void _update_thread_id()
  {
    ThreadContext* const thread_context = current_thread_context();

    if (thread_context)
    {
      thread_context->_thread_id = std::to_string(get_thread_id());
    }
  }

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
    _marked_records_in_queues = false;
    _release_memory(_active_thread_contexts_cache);
    _release_memory(_thread_contexts_with_cached_transit_events);
    _release_memory(_batch_idle_thread_contexts);
    _release_memory(_new_thread_contexts);
    _batch_drained_thread_context = nullptr;
    _batch_interrupted = false;
    _interrupt_mdc_reads_on_stop = false;
    _release_memory(_active_sinks_cache);
    _active_sinks_cache_generation = 0;
    _named_arg_value_buffer = fmtquill::memory_buffer{};
    _named_args_template_cache.clear();
    _release_memory(_runtime_named_format);
    _release_memory(_runtime_arg_names);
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
    QUILL_CATCH_ALL() { _notify_current_exception(); }
#endif
  }

#if !defined(QUILL_NO_EXCEPTIONS)
  /**
   * Reports the exception that is being handled. Best effort: a failure to report it, e.g. to
   * allocate the message, is ignored, so that the caller's handling completes
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _notify_current_exception(
    char const* prefix = "") noexcept
  {
    QUILL_TRY
    {
      QUILL_TRY { throw; }
      QUILL_CATCH(std::exception const& e) { _notify_error(std::string{prefix} + e.what()); }
      QUILL_CATCH_ALL() { _notify_error(std::string{prefix} + "Caught unhandled exception."); }
    }
    QUILL_CATCH_ALL() {}
  }
#endif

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
    _invoke_error_notifier(error_notifier, error_message);
  }

  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _invoke_error_notifier(std::function<void(std::string const&)> const& error_notifier,
                                                                  std::string const& error_message)
  {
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

  QUILL_NODISCARD bool _stopping_without_drain() const noexcept
  {
    return _interrupt_mdc_reads_on_stop && !_is_worker_running.load(std::memory_order_relaxed);
  }

  /**
   * Waits while another thread writes, for two writes at most. It polls: a thread that logs without
   * a pause would lock the mutex again each time before a thread that sleeps on it wakes up
   * @return a lock that does not own the mutex if another thread has written the records of this one
   */
  QUILL_NODISCARD std::unique_lock<std::mutex> _lock_synchronous_mutex()
  {
    std::unique_lock<std::mutex> lock{_synchronous_mutex, std::defer_lock};

    // A fork() goes first. It would wait too long for threads that log all the time
    auto const try_lock = [this, &lock]()
    { return (_fork_state.load() == ForkState::None) && lock.try_lock(); };

    if (try_lock())
    {
      return lock;
    }

    // The number of the next write to start, which includes the records of this thread. Read with
    // fetch_add(), as after a load that write could still miss them
    uint64_t const next_write = _started_writes.fetch_add(0) + 1;
    uint32_t attempt{0};

    while (_finished_write.load() < next_write)
    {
      if (try_lock())
      {
        break;
      }

      // Not marked while it waits: a signal handler on this thread can then stop the backend, e.g.
      // with exit()
      LoggerBase::set_current_thread_is_backend_thread(false);

      if (attempt < 64)
      {
        yield_thread();
      }
      else
      {
        // Windows yields for the short time. Its sleeps can take 16 ms
        sleep_for_ns((attempt < 500) ? 20'000 : 1'000'000);
      }

      LoggerBase::set_current_thread_is_backend_thread(true);
      ++attempt;
    }

    return lock;
  }

  /** Makes the log calls of every logger call `run_backend`, or ends that with nullptr */
  void _set_synchronous(RunBackendFunction run_backend) noexcept
  {
    synchronous_backend().store(run_backend);
    _logger_manager.set_synchronous(run_backend != nullptr);
  }

  /**
   * The poll of BackendOptions::synchronous: writes the records that the threads have logged so far
   * and flushes the sinks. It does not wait for empty queues, as other threads can keep logging.
   * @param is_retry see LoggerBase::run_synchronous_backend()
   */
  void _write_logged_records(bool is_retry = false)
  {
#if defined(QUILL_NO_EXCEPTIONS)
    ErrorReceiverScope const error_receiver_scope{*this};
#endif

    // The second pass is for what the sinks logged in the first one, which is in the queue of this
    // thread. A retry does not flush the sinks again
    uint32_t const number_of_passes{is_retry ? 0u : 2u};

    for (uint32_t pass = 0; pass < number_of_passes; ++pass)
    {
      _run_guarded(
        [this, pass]()
        {
          if (_signal_handler_flush_context.flush_requests.load(std::memory_order_relaxed) !=
              _signal_handler_flush_context.flush_requests_served.load(std::memory_order_relaxed))
          {
            _flush_for_signal_handler();
          }

          uint64_t const write_number = _started_writes.fetch_add(1) + 1;
          _mark_logged_records();
          _write_marked_records();

          bool const run_periodic_tasks{pass == 0};
          _flush_and_run_active_sinks(run_periodic_tasks, std::chrono::milliseconds{0},
                                      SinkFlushReason::AfterRecord, true);
          _finished_write.store(write_number, std::memory_order_release);

          if (_has_failed_events())
          {
            // Checked first, as the call reads the clock
            _check_failure_counter(nullptr, true);
          }

          _try_shrink_empty_transit_event_buffers();

          _cleanup_invalidated_loggers();
          _new_thread_contexts.clear(); // Only a batch needs them

          if (!finishing_thread_flag())
          {
            // Not on a thread that finishes: when the destructor of another thread-local object
            // logs, it still uses the context that it has given up
            _cleanup_invalidated_thread_contexts();
          }
        });

      ThreadContext const* const thread_context = current_thread_context();
      if (!thread_context || (_queue_bytes_read(*thread_context) == _queue_bytes_written(*thread_context)))
      {
        return;
      }
    }

    // What the sinks logged in the second one is only written, as a log call can wait for the space
    // in the queue, and the next call flushes it: a sink that logs about each flush, or fails each
    // time with an error_notifier that logs, would never let this one return.
    //
    // A retry writes only the queue of this thread: a sink that logs about each record of a busy
    // thread would never let it return. A thread that finishes has no context and writes them all
    ThreadContext const* const only_thread{is_retry ? current_thread_context() : nullptr};

    _run_guarded(
      [this, only_thread]()
      {
        _mark_logged_records(only_thread);
        _write_marked_records();
      });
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

    if (QUILL_UNLIKELY(_signal_handler_flush_context.flush_requests.load(std::memory_order_relaxed) !=
                       _signal_handler_flush_context.flush_requests_served.load(std::memory_order_relaxed)))
    {
      _flush_for_signal_handler();
    }

    // Read all frontend queues and cache the log statements and the metadata as TransitEvents
    size_t const cached_transit_events_count = _populate_transit_events_from_frontend_queues(true);

    bool idle = (cached_transit_events_count == 0);
    if (!idle)
    {
      // After a batch runs out of reads, sees a refill or stops for the grace period, try one
      // event first. Otherwise another refill after each scan can prevent the first write of
      // every batch, and after the wall clock steps back a deferred head can hold them all.
      bool const single_event = _batch_interrupted
        ? (_batch_reads_left == 0)
        : (cached_transit_events_count < _options.transit_events_soft_limit);
      if (single_event)
      {
        idle = !_process_lowest_timestamp_transit_event<false>();

        // While an MDC read still limits selection, a new batch can spend a full read on MDC
        // updates without writing the next cached record. While the grace period holds the event,
        // a batch would stop again.
        if (_batch_interrupted &&
            ((!idle && !_read_limit) || _thread_contexts_with_cached_transit_events.empty()))
        {
          _batch_interrupted = false;
        }
      }
      else
      {
        _process_transit_events_batch(cached_transit_events_count, true);
      }

      // A busy worker might never reach the idle check. Sample the clock after each batch
      // or every 64 single-event polls so we do not read it for each record.
      ++_busy_polls;
      if (!idle && (!single_event || _busy_polls >= 64))
      {
        _busy_polls = 0;
        _check_failure_counter(nullptr, true);
      }
    }

    if (idle)
    {
      // force flush all remaining messages
      bool const sinks_flushed =
        _flush_and_run_active_sinks(true, _options.sink_min_flush_interval, SinkFlushReason::Periodic);

      // check for any dropped events / blocked threads
      _check_failure_counter(nullptr, true);

      // This is useful when BackendTscClock is used to keep it up to date
      _resync_rdtsc_clock();

      // Also check if all queues are empty
      bool const queues_and_events_empty = _check_frontend_queues_and_cached_transit_events_empty();
      if (queues_and_events_empty)
      {
        _try_shrink_empty_transit_event_buffers();
      }

      // A cached record can be waiting behind a deferred head. Skip the sleep when
      // a queue still has work after a full read of MDC updates.
      bool const waiting_for_grace_period = !queues_and_events_empty && !_read_limit &&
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

          if (!sinks_flushed)
          {
            // Records written since the last flush must not stay in the buffers for a long sleep
            timeout = (std::min)(timeout, std::chrono::nanoseconds{_options.sink_min_flush_interval});
          }

          _wake_up_cv.wait_for(lock, timeout, [this] { return _wake_up_flag; });

          // set the flag back to false since we woke up here
          _wake_up_flag = false;

          // Only notify() contends with the short resync under the wake-up mutex.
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

    // An allocation failure before a record is decoded can exit this poll before the end hook runs.
    // poll hook
    if (QUILL_UNLIKELY(static_cast<bool>(_options.backend_worker_on_poll_end)))
    {
      _invoke_poll_end_once(poll_end_called);
    }
  }

  /**
   * Logging thread init function
   */
  QUILL_ATTRIBUTE_COLD void _init(BackendOptions const& options, bool allow_thread_migration = false)
  {
    _options = options;
    _process_id = std::to_string(get_process_id());
    _draining_shutdown_diagnostics = false;
    _last_error_notification.clear();
    _next_error_notification_time = std::chrono::steady_clock::now();
    _next_failure_report = (std::chrono::steady_clock::time_point::min)();
    _busy_polls = 0;
    _is_rdtsc_clock_config_valid.store(_options.sleep_duration <= _options.rdtsc_resync_interval,
                                       std::memory_order_relaxed);

    if (_options.check_printable_char)
    {
      _printable_chars = make_printable_chars(_options.check_printable_char);
    }

    (void)get_thread_name();

    // Keeps get_scoped_thread_context_impl() and the shared state of LoggerBase emitted with the
    // backend, in every worker mode, for compilers without QUILL_ATTRIBUTE_USED (MSVC). The
    // pointers must be volatile: MSVC drops an unused address and then does not emit the function,
    // so the files that log fail to link. The first is not called, which would give this thread a
    // thread context, and calls of the others below can be inlined
    auto const volatile scoped_thread_context_impl{&get_scoped_thread_context_impl};
    auto const volatile backend_thread_flag_impl{&backend_thread_flag};
    auto const volatile backend_running_flag_impl{&backend_running_flag};
    auto const volatile synchronous_backend_impl{&synchronous_backend};
    (void)scoped_thread_context_impl;
    (void)backend_thread_flag_impl;
    (void)backend_running_flag_impl;
    (void)synchronous_backend_impl;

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
        thread_context->_backend_mdc_state->rebuild_formatted_mdc(_options.mdc_format);
      }
    }

    // Publish the final identity only after initialization succeeds and before a handler
    // can see a running worker. A migratable manual worker has no permanent owner.
    uint32_t const worker_thread_id = get_thread_id();
    _worker_thread_id.store(allow_thread_migration ? 0u : worker_thread_id);
    LoggerBase::set_current_thread_is_backend_thread(!allow_thread_migration);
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

      // An allocation failure before a record is decoded can end the drain early. FileSink still
      // flushes on destruction.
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
  }

  /**
   * Serves the handlers that wait in flush_through_backend(): writes the records that the threads
   * logged before the handlers asked, then the messages of the handlers, and flushes the sinks.
   *
   * These are the records that are in the queues now, see _mark_logged_records(), whatever their
   * timestamps: the clock of a logger can be ahead of the system time, or be the time of a
   * simulation. The threads can keep logging, and what they log from here on is not read, so it
   * does not keep the handlers waiting.
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _flush_for_signal_handler()
  {
    // A request made from here on is served by the next poll
    uint64_t const requests = _signal_handler_flush_context.flush_requests.load(std::memory_order_acquire);

    // Read after the requests: a handler stores its message before it makes its request
    SignalHandlerMessages const messages = pending_signal_handler_messages();

    // If this throws, e.g. when discovering new queues fails, the requests wait for the next poll
    _drain_for_signal_handler(messages);

    clear_signal_handler_messages(messages);
    _signal_handler_flush_context.flush_requests_served.store(requests, std::memory_order_release);
  }

  /** Drains the marked records, writes any signal messages and flushes the sinks. */
  QUILL_ATTRIBUTE_COLD void _drain_for_signal_handler(SignalHandlerMessages const& messages)
  {
    // The time of the messages of the handlers. The records that the threads log from here on
    // are written after the messages
    uint64_t const request_time = detail::get_system_time_ns();

    // A removal of loggers that waits for its own mark goes on with this later one, which also
    // covers its records
    _mark_logged_records();

    // Guarded: a record that cannot be read, e.g. without memory for it, does not keep the
    // handlers waiting. A stop without draining does not end it at an MDC update: the marks
    // bound the drain, and the handlers expect every record before them to be written
    bool const interrupt_mdc_reads_on_stop = _interrupt_mdc_reads_on_stop;
    _interrupt_mdc_reads_on_stop = false;
    _run_guarded([this]() { _write_marked_records(); });
    _interrupt_mdc_reads_on_stop = interrupt_mdc_reads_on_stop;

    if (messages.any())
    {
      bool has_logger{false};

      _run_guarded(
        [&]()
        {
          // Flushed before the messages too: finding their logger waits for the lock of the
          // loggers, which the thread in the handler can hold, and the records are then flushed
          // already
          _flush_and_run_active_sinks(false, std::chrono::milliseconds{0}, SinkFlushReason::Explicit, true);
          has_logger = _write_signal_handler_messages(messages, request_time);
        });

#if defined(_WIN32)
      if (messages.console_signal != 0)
      {
        // Also stored, as false, when the lambda throws. Published by the served count, see
        // on_console_signal()
        _signal_handler_flush_context.console_message_has_logger.store(has_logger, std::memory_order_relaxed);
      }
#endif
    }

    // Guarded on its own, so that the handlers are released also when it fails
    _run_guarded(
      [&]()
      {
        _flush_and_run_active_sinks(false, std::chrono::milliseconds{0}, SinkFlushReason::Explicit, true);
      });
  }

  /**
   * Writes the records before the marks of _mark_logged_records(), and the events that are cached,
   * in the order of their timestamps.
   *
   * Each queue is read up to its mark and no further. So what is written is known when this
   * starts, and it ends also while threads keep logging, e.g. with the clock of a replay, whose
   * records are older than every record of the system clock and would be written before it for
   * as long as they come.
   *
   * Cold, although each log call with BackendOptions::synchronous runs it: otherwise GCC inlines
   * the processing of an event here too, and compiles the poll of the backend thread differently.
   */
  QUILL_ATTRIBUTE_COLD void _write_marked_records()
  {
    // Read without the grace period: no record waits for the cutoff of an earlier read. Selected
    // as in a batch, which does not read past the marks to look for a hidden record. An
    // interrupted batch does not go on after this: its records are written here
    _grace_timestamp_limit = (std::numeric_limits<uint64_t>::max)();
    _batch_interrupted = false;

    while (true)
    {
      // A thread with nothing cached can have the oldest record in its queue, so it is read first
      _thread_contexts_with_cached_transit_events.clear();

      for (ThreadContext* thread_context : _active_thread_contexts_cache)
      {
        if (thread_context->_transit_event_buffer->empty())
        {
          if (thread_context->has_unbounded_queue_type())
          {
            _read_marked_records(thread_context->get_spsc_queue_union().unbounded_spsc_queue, *thread_context);
          }
          else
          {
            _read_marked_records(thread_context->get_spsc_queue_union().bounded_spsc_queue, *thread_context);
          }
        }

        if (!thread_context->_transit_event_buffer->empty())
        {
          _add_thread_context_with_cached_events(*thread_context);
        }
      }

      if (_thread_contexts_with_cached_transit_events.empty())
      {
        if (!_loggers_pending_removal.empty())
        {
          // The drain also finished the pending removal's records. Mark the empty buffers
          // before normal polling refills them, or repeated flushes can keep extending the
          // removal to records logged through other loggers.
          _mark_cached_records();
        }

        return;
      }

      // Until the events of a thread run out. That thread is then read again
      size_t const threads_with_cached_events = _thread_contexts_with_cached_transit_events.size();

      while (_thread_contexts_with_cached_transit_events.size() == threads_with_cached_events)
      {
        _process_lowest_timestamp_transit_event<true>();
      }
    }
  }

  /**
   * Reads the records of a thread that are before its mark, until its buffer has
   * transit_events_hard_limit events. MDC events are applied on the way and add no event
   */
  template <typename TFrontendQueue>
  void _read_marked_records(TFrontendQueue& frontend_queue, ThreadContext& thread_context)
  {
    bool has_read{false};

    while (!_has_reached(frontend_queue.bytes_read(), thread_context._marked_records_target) &&
           (thread_context._transit_event_buffer->size() < _options.transit_events_hard_limit))
    {
      std::byte* read_pos;

      if constexpr (std::is_same_v<TFrontendQueue, UnboundedSPSCQueue>)
      {
        read_pos = _read_unbounded_frontend_queue(frontend_queue, &thread_context);
      }
      else
      {
        read_pos = frontend_queue.prepare_read();
      }

      if (!read_pos)
      {
        // Not before the mark: the records before it are published, and the reader of an
        // unbounded queue skips its empty nodes
        break;
      }

      std::byte const* const read_begin = read_pos;
      bool head_deferred{false};

      if (!_populate_transit_event_from_frontend_queue(
            read_pos, &thread_context, (std::numeric_limits<uint64_t>::max)(), 0, head_deferred))
      {
        // The buffer of the thread could not grow. Writing its events makes room
        break;
      }

      frontend_queue.finish_read(static_cast<size_t>(read_pos - read_begin));
      has_read = true;
    }

    if (has_read)
    {
      frontend_queue.commit_read();

      // A poll can have left the first of these records waiting for the grace period. Its
      // deadline is not the deadline of the record that the thread logs next
      thread_context._timestamp_ordering_grace_deadline = 0;
    }

    if constexpr (std::is_same_v<TFrontendQueue, UnboundedSPSCQueue>)
    {
      // Frees a node that Frontend::shrink_thread_local_queue() has replaced: the thread can have
      // finished, or not log again for long
      (void)_read_unbounded_frontend_queue(frontend_queue, &thread_context);
    }
  }

  /**
   * Writes the messages that the handlers wait for. The handlers do not log: the backend thread
   * writes their messages to the sinks of the logger of BackendOptions::signal_handler_logger_name,
   * or of the first logger that is not excluded, after reporting a named logger it cannot find.
   *
   * Nothing is written when no logger can take them, e.g. the application has only the loggers of
   * csv, binary or pcap writers, which are not selected unless signal_handler_logger_name names
   * one, so that a message does not end up in their files.
   * @param messages the messages to write, see pending_signal_handler_messages()
   * @param request_time the system time at which the backend thread started to serve them
   * @return true if it found a logger for the messages
   */
  bool _write_signal_handler_messages(SignalHandlerMessages const& messages, uint64_t request_time)
  {
    LoggerBase* logger_base{nullptr};

    if (!_options.signal_handler_logger_name.empty())
    {
      logger_base = _logger_manager.get_logger(_options.signal_handler_logger_name);

      if (!logger_base)
      {
        _notify_error(_get_local_time_str() + " Quill WARNING: The logger \"" + _options.signal_handler_logger_name +
                      "\" of BackendOptions::signal_handler_logger_name is not available, trying "
                      "the first valid logger for the signal handler messages");
      }
    }

    if (!logger_base)
    {
      logger_base = _logger_manager.get_valid_logger(_options.signal_handler_excluded_logger_substrings);
    }

    if (!logger_base)
    {
      return false;
    }

    write_signal_handler_messages(
      messages,
      [this, logger_base, request_time](MacroMetadata const& macro_metadata, uint32_t thread_id, auto const&... args)
      {
        _write_signal_handler_message(*logger_base, macro_metadata, thread_id, request_time, args...);
      });

    return true;
  }

  /** A retired thread can still have queued records when the OS reuses its id. */
  QUILL_NODISCARD ThreadContext const* _find_thread_context(std::string const& thread_id) const
  {
    for (ThreadContext const* thread_context : _active_thread_contexts_cache)
    {
      if ((thread_context->_thread_id == thread_id) && thread_context->is_valid())
      {
        return thread_context;
      }
    }

    return nullptr;
  }

  /**
   * Formats a message of a signal handler and writes it to the sinks of `logger_base`, for the
   * thread with id `thread_id`, which waits in the handler
   * @param request_time see _write_signal_handler_messages()
   */
  template <typename... TArgs>
  void _write_signal_handler_message(LoggerBase& logger_base, MacroMetadata const& macro_metadata,
                                     uint32_t thread_id, uint64_t request_time, TArgs const&... args)
  {
    // As for a record that a thread logs, the level of the logger decides
    if (!logger_base.should_log_statement(macro_metadata.log_level()))
    {
      return;
    }

    fmtquill::memory_buffer message;
    fmtquill::vformat_to(
      fmtquill::appender{message},
      fmtquill::string_view{macro_metadata.message_format(), macro_metadata.message_format_size()},
      fmtquill::make_format_args(args...));

    if (_options.check_printable_char)
    {
      // As for a record with a string argument, which each of these messages has
      (void)sanitize_non_printable_chars(message, _printable_chars);
    }

    if (_encodes_args(logger_base, macro_metadata))
    {
      // A sink that writes the arguments gets the message, see _split_encoded_args()
      _append_encoded_args_size(message, 0, true);
    }

    TransitEvent transit_event;
    transit_event.macro_metadata = &macro_metadata;
    transit_event.logger_base = &logger_base;
    transit_event.formatted_msg = std::string_view{message.data(), message.size()};

    // Not before the newest record that was written, whose clock can be ahead of the system
    // time. That record is known only while the order of the timestamps is checked, see
    // _check_output_timestamp_order()
    transit_event.timestamp = (std::max)(request_time, _last_output_timestamp);

    // The clock of a logger runs on the threads that log, so a custom clock of epoch time is not
    // asked for the time here, and the system time of the message is not compared with its time
    if (!_has_custom_epoch_clock(transit_event))
    {
      _check_output_timestamp_order(transit_event);
    }

    std::string const thread_id_text = std::to_string(thread_id);
    ThreadContext const* const thread_context = _find_thread_context(thread_id_text);

    if (thread_context)
    {
      // Its records have been read, so these are the fields it had when it entered the handler
      _set_transit_event_mdc(*thread_context, &transit_event);
    }

    _dispatch_transit_event_to_sinks(transit_event, thread_id_text,
                                     thread_context ? thread_context->_thread_name : std::string{});

    // As for a record that a thread logs, a message of this level writes the backtrace
    if ((transit_event.log_level() >= logger_base._backtrace_flush_level) && logger_base._backtrace_storage)
    {
      logger_base._backtrace_storage->process(
        [this](TransitEvent const& te, std::string const& te_thread_id, std::string const& te_thread_name)
        { _dispatch_transit_event_to_sinks(te, te_thread_id, te_thread_name); });
    }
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
    _read_limit.reset();
    _grace_timestamp_limit = (std::numeric_limits<uint64_t>::max)();

    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      QUILL_ASSERT(thread_context->has_unbounded_queue_type() || thread_context->has_bounded_queue_type(),
                   "Invalid queue type in BackendWorker::_read_and_decode_frontend_queues()");

      size_t cached_transit_events_count{0};

      // Only a batch needs to distinguish a deferred head from a failed read.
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
        _add_thread_context_with_cached_events(*thread_context);
        total_cached_transit_events_count += cached_transit_events_count;
      }
    }

    return total_cached_transit_events_count;
  }

  /**
   * Look for an earlier event after an unbounded queue spent a whole read on MDC updates.
   * When the clocks agree, stop once an update's _mdc_read_bound() reaches the candidate.
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _recheck_frontend_queues(TransitEvent const* candidate)
  {
    _update_active_thread_contexts_cache();
    auto const [ts_now, steady_ts_now] = _grace_period_cutoffs(true);
    _read_limit.reset();
    _grace_timestamp_limit = (std::numeric_limits<uint64_t>::max)();

    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      if (!thread_context->has_unbounded_queue_type() || !thread_context->_transit_event_buffer->empty())
      {
        continue;
      }

      bool head_deferred{false};
      size_t const cached = _read_and_decode_frontend_queue<true>(
        thread_context->get_spsc_queue_union().unbounded_spsc_queue, thread_context, ts_now,
        steady_ts_now, head_deferred, candidate);
      if (cached != 0)
      {
        _add_thread_context_with_cached_events(*thread_context);
      }
    }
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
   * @tparam Recheck read at most one event up to the current write position
   * @tparam TFrontendQueue the queue type
   * @param frontend_queue queue
   * @param thread_context thread context
   * @param ts_now timestamp now
   * @param steady_ts_now steady-clock cutoff shared by this scan
   * @param head_deferred set to true when the reading stops at a record that waits for the grace
   * period, which is newer than ts_now
   * @param candidate on a recheck, stop at an MDC update that the candidate can precede
   * @return size of the transit_event_buffer
   */
  template <bool Recheck = false, typename TFrontendQueue>
  QUILL_ATTRIBUTE_HOT size_t _read_and_decode_frontend_queue(TFrontendQueue& frontend_queue,
                                                             ThreadContext* thread_context, uint64_t ts_now,
                                                             uint64_t steady_ts_now, bool& head_deferred,
                                                             QUILL_MAYBE_UNUSED TransitEvent const* candidate = nullptr)
  {
    // A normal read takes at most one queue capacity or the transit buffer's hard limit.
    // On a recheck a pending record can be several nodes away. The producer publishes
    // complete records, so the current byte count bounds the search even as it logs more.
    size_t const byte_limit = Recheck ? frontend_queue.bytes_written() - frontend_queue.bytes_read()
                                      : frontend_queue.capacity();
    size_t const event_limit = Recheck ? 1u : _options.transit_events_hard_limit;
    size_t total_bytes_read{0};

    while ((total_bytes_read < byte_limit) && (thread_context->_transit_event_buffer->size() < event_limit))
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
        _evict_queue_from_cpu_cache(frontend_queue);
        break;
      }

      std::byte const* const read_begin = read_pos;

      if (!_populate_transit_event_from_frontend_queue(read_pos, thread_context, ts_now, steady_ts_now, head_deferred))
      {
        // If _populate_transit_event_from_frontend_queue returns false, stop reading
        _evict_queue_from_cpu_cache(frontend_queue);
        break;
      }

      // Finish reading
      QUILL_ASSERT(
        read_pos >= read_begin,
        "read_pos must be >= read_begin in BackendWorker::_read_and_decode_frontend_queue()");

      auto const bytes_read = static_cast<size_t>(read_pos - read_begin);
      frontend_queue.finish_read(bytes_read);
      // The queue positions include the padding at the end of each record.
      total_bytes_read += Recheck ? align_queue_record_size(bytes_read) : bytes_read;

      if constexpr (Recheck)
      {
        auto const& buffer = *thread_context->_transit_event_buffer;
        if ((total_bytes_read < byte_limit) && _recheck_reached_candidate(buffer, candidate))
        {
          // Keep this bound in case another queue reveals an earlier record on a different clock.
          _limit_poll_to(buffer.uncommitted_event());
          break;
        }
      }
    }

    size_t const cached_transit_events_count = thread_context->_transit_event_buffer->size();

    if (total_bytes_read != 0)
    {
      if constexpr (!Recheck && std::is_same_v<TFrontendQueue, UnboundedSPSCQueue>)
      {
        _check_mdc_read_limit(frontend_queue, thread_context, total_bytes_read, byte_limit);
      }

      // If we read something from the queue, we commit all the reads together at the end.
      // This strategy enhances cache coherence performance by updating the shared atomic flag
      // only once.
      frontend_queue.commit_read();
    }

    return cached_transit_events_count;
  }

  /** See BackendOptions::evict_queue_from_cpu_cache */
  template <typename TFrontendQueue>
  void _evict_queue_from_cpu_cache(TFrontendQueue& frontend_queue) const noexcept
  {
    if (_options.evict_queue_from_cpu_cache)
    {
      frontend_queue.evict_read_lines();
    }
  }

  /**
   * The earliest timestamp of the records behind an MDC update, on the clock of the update. The
   * next record of the thread can use another wall clock, e.g. the system clock after an update
   * through a TSC logger, so a wall-clock update allows one grace period for the difference.
   */
  QUILL_NODISCARD uint64_t _mdc_read_bound(TransitEvent const& update) const noexcept
  {
    if (_has_custom_epoch_clock(update))
    {
      return update.timestamp;
    }

    uint64_t const grace_ns =
      static_cast<uint64_t>(_options.log_timestamp_ordering_grace_period.count()) * 1'000u;
    return (update.timestamp > grace_ns) ? (update.timestamp - grace_ns) : 0;
  }

  /** Stop searching a backlog of MDC updates once the candidate can precede them on its own clock. */
  QUILL_NODISCARD bool _recheck_reached_candidate(TransitEventBuffer const& buffer,
                                                  TransitEvent const* candidate) const noexcept
  {
    if (!candidate || !buffer.empty())
    {
      return false;
    }

    auto const& update = buffer.uncommitted_event();
    LoggerBase const& candidate_logger = *candidate->logger_base;
    return _same_clock(*update.logger_base, candidate_logger._clock_source, candidate_logger._user_clock) &&
      (_mdc_read_bound(update) >= candidate->timestamp);
  }

  /** A full read of only MDC updates can leave more records in an unbounded queue. */
  void _check_mdc_read_limit(UnboundedSPSCQueue& queue, ThreadContext* thread_context,
                             size_t bytes_read, size_t byte_limit)
  {
    if (QUILL_UNLIKELY((bytes_read >= byte_limit) && thread_context->_transit_event_buffer->empty()))
    {
      // Check before publishing the read, skipping empty nodes as in the read loop.
      std::byte const* const next_record = _read_unbounded_frontend_queue(queue, thread_context);
      if (next_record)
      {
        _limit_poll_to(thread_context->_transit_event_buffer->uncommitted_event());
      }
    }
  }

  /** The latest timestamp a single-event poll may write without looking for more records. */
  struct ReadLimit
  {
    UserClockSource const* user_clock;
    uint64_t timestamp;
    ClockSourceType clock_source;
    bool mixed_clocks{false};
  };

  /**
   * A record bounds the search for an earlier one only on the clock of its logger. Clocks that
   * follow wall time can still differ, e.g. a device clock ahead of the system clock.
   */
  QUILL_NODISCARD static bool _same_clock(LoggerBase const& logger_base, ClockSourceType clock_source,
                                          UserClockSource const* user_clock) noexcept
  {
    return (logger_base._clock_source == clock_source) && (logger_base._user_clock == user_clock);
  }

  /**
   * A thread can set MDC with a system logger and then log on a replay clock. A record
   * on the same clock as the update can go first if it is no newer than _mdc_read_bound().
   * Different clocks need a recheck of the queues before selecting a record.
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _limit_poll_to(TransitEvent const& update) noexcept
  {
    LoggerBase const& logger_base = *update.logger_base;
    if (!_read_limit)
    {
      _read_limit = ReadLimit{logger_base._user_clock, _mdc_read_bound(update), logger_base._clock_source};
    }
    else if (_same_clock(logger_base, _read_limit->clock_source, _read_limit->user_clock))
    {
      _read_limit->timestamp = (std::min)(_read_limit->timestamp, _mdc_read_bound(update));
    }
    else
    {
      _read_limit->mixed_clocks = true;
    }
  }

  /**
   * Lazy initialization of the rdtsc clock on the backend thread, only if a logger uses it.
   * Calibrating the tick rate the first time takes about 10 ms.
   * @return the clock, now published in _rdtsc_clock
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE RdtscClock const* _init_rdtsc_clock()
  {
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

    return _rdtsc_clock_owner.get();
  }

  /**
   * Converts the timestamp of the first record that uses the rdtsc clock, or of any record with
   * BackendOptions::synchronous, which reads the system clock instead
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE uint64_t _time_since_epoch_without_clock(uint64_t rdtsc_value)
  {
    return _options.synchronous ? RdtscClock::system_time_at(rdtsc_value, _synchronous_clock_base)
                                : _init_rdtsc_clock()->time_since_epoch(rdtsc_value);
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

  /**
   * Decodes the arguments of the record at read_pos into _format_args_store. When decoding throws,
   * reports the error and moves read_pos past the arguments: the record is dropped, as decoding it
   * again could read objects that were already moved out of the queue
   * @return false if the record is dropped
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool _decode_args(FormatArgsDecoder format_args_decoder, std::byte*& read_pos)
  {
    QUILL_MAYBE_UNUSED std::byte* const args_begin = read_pos;
    QUILL_TRY { format_args_decoder(read_pos, &_format_args_store); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      read_pos = args_begin;
      format_args_decoder(read_pos, nullptr);
      _notify_current_exception("Quill ERROR: Dropped a record that failed to decode: ");
      return false;
    }
#endif
    return true;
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

    // Clear the decoded arguments on every exit, also destroying the objects that a
    // DeferredFormatCodec formats in the queue. A record whose decoding fails is dropped, see
    // _decode_args(). Only a failure before its arguments are decoded, e.g. to allocate a transit
    // event or to copy runtime metadata, leaves the record to be read again on the next poll.
    struct FormatArgsStoreClearer
    {
      ~FormatArgsStoreClearer() { store.clear(); }
      DynamicFormatArgStore& store;
    } format_args_store_clearer{_format_args_store};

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
      // Converting the literal to std::string can still throw if memory remains exhausted.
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
    TimestampType const timestamp_type = transit_event->logger_base->_timestamp_type;

    QUILL_ASSERT(timestamp_type == TimestampType::TscTicks || timestamp_type == TimestampType::EpochNanoseconds ||
                   timestamp_type == TimestampType::WallClockNanoseconds,
                 "Clock returned an invalid TimestampType");

    if (timestamp_type == TimestampType::TscTicks)
    {
      // If using the rdtsc clock, convert the value to nanoseconds since epoch.
      // This conversion ensures that every transit inserted in the buffer below has a timestamp in
      // nanoseconds since epoch, allowing compatibility with Logger objects using different clocks.
      RdtscClock const* rdtsc_clock = _rdtsc_clock.load(std::memory_order_relaxed);

      // Convert the rdtsc value to nanoseconds since epoch.
      transit_event->timestamp = QUILL_LIKELY(rdtsc_clock != nullptr)
        ? rdtsc_clock->time_since_epoch(transit_event->timestamp)
        : _time_since_epoch_without_clock(transit_event->timestamp);
    }

    // The event of the record as the frontend wrote it. Decoding a dynamic metric and applying
    // runtime metadata replace macro_metadata, which then holds a Metric and a Log event
    MacroMetadata::Event const event = transit_event->macro_metadata->event();

    bool const is_mdc_event = (event == MacroMetadata::Event::MdcSet) ||
      (event == MacroMetadata::Event::MdcErase) || (event == MacroMetadata::Event::MdcClear) ||
      (event == MacroMetadata::Event::MdcPush) || (event == MacroMetadata::Event::MdcPop);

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
        // A newer record on another queue can reach its steady deadline first. Remember the
        // earliest waiting timestamp of the threads that have no cached event to compare.
        if (thread_context->_transit_event_buffer->empty())
        {
          _grace_timestamp_limit = (std::min)(_grace_timestamp_limit, transit_event->timestamp);
        }
        head_deferred = true;
        return false;
      }
    }

    if (event == MacroMetadata::Event::DynamicMetric)
    {
      if (!_decode_dynamic_metric(read_pos, transit_event))
      {
        return true;
      }
    }

    if ((event != MacroMetadata::Event::Metric) && (event != MacroMetadata::Event::DynamicMetric))
    {
      uintptr_t const decoder_bits = static_cast<uintptr_t>(_load_header_word(header, 3));
      FormatArgsDecoder format_args_decoder;
      std::memcpy(&format_args_decoder, &decoder_bits, sizeof(format_args_decoder));

      // A plain log record can borrow its message from the static metadata. Even an
      // unused argument must be decoded, and an active MDC needs a snapshot.
      if (format_args_decoder == decoder_ptr<> && event == MacroMetadata::Event::Log &&
          transit_event->macro_metadata->has_no_braces() && !thread_context->_backend_mdc_state)
      {
        thread_context->_transit_event_buffer->push_back_literal();
        return true;
      }

      if (is_mdc_event)
      {
        return _apply_mdc_event(*thread_context, event, format_args_decoder, read_pos);
      }
      else
      {
        bool const is_static_runtime_metadata = (event == MacroMetadata::Event::LogWithStaticRuntimeMetadata);
        bool const is_dynamic_runtime_metadata =
          (event == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy) ||
          (event == MacroMetadata::Event::LogWithRuntimeMetadataShallowCopy) ||
          (event == MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy);

        if (is_static_runtime_metadata || is_dynamic_runtime_metadata)
        {
          _apply_runtime_metadata(read_pos, transit_event, *thread_context->_transit_event_buffer);
        }

        switch (event)
        {
        default:
        {
          // Format log records with or without runtime metadata.
          if (!_decode_args(format_args_decoder, read_pos))
          {
            return true;
          }

          MacroMetadata const& macro_metadata = *transit_event->macro_metadata;

          // The message is formatted where it is kept, after the messages of the buffered events
          fmtquill::detail::buffer<char>& formatted_msg =
            thread_context->_transit_event_buffer->back_message();

          bool const encodes_args =
            QUILL_UNLIKELY(transit_event->logger_base->_encoded_args != LoggerBase::EncodedArgs::Unused) &&
            _encodes_args(*transit_event->logger_base, macro_metadata);

          if (encodes_args && _encode_args_only(*thread_context, transit_event, formatted_msg, is_dynamic_runtime_metadata))
          {
            break;
          }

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
              process_named_args_format_message(
                {macro_metadata.message_format(), macro_metadata.message_format_size()},
                _runtime_named_format, _runtime_arg_names);

              (void)_populate_formatted_named_args(transit_event, _runtime_arg_names);
              _populate_formatted_log_message(transit_event, formatted_msg, _runtime_named_format.data(),
                                              _runtime_named_format.size(), nullptr);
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

              bool const built_from_values = has_all_values && named_args_template.can_build_from_values();
              bool const values_need_check = _populate_formatted_log_message(
                transit_event, formatted_msg, positional_format.data(), positional_format.size(),
                built_from_values ? &named_args_template : nullptr);

              // Each named value occurs verbatim in a successfully assembled message. When that
              // message contained no rejected byte, only additional, unprinted values need checking.
              if (!built_from_values || values_need_check ||
                  (transit_event->extra_data->named_args.size() != named_args_template.arg_names().size()))
              {
                _sanitize_named_arg_values(transit_event);
              }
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

          if (encodes_args)
          {
            _append_encoded_args(*transit_event, formatted_msg, is_dynamic_runtime_metadata);
          }
          break;
        }
        case MacroMetadata::Event::Binary:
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
          break;
        }
        case MacroMetadata::Event::InitBacktrace:
        {
          transit_event->event_payload =
            TransitEvent::BacktraceConfig{Codec<uint32_t>::decode_arg(read_pos),
                                          static_cast<LogLevel>(Codec<uint8_t>::decode_arg(read_pos))};
          break;
        }
        case MacroMetadata::Event::Flush:
        {
          // if this is a flush event then we do not need to format anything for the
          // transit_event, but we need to set the transit event's flush_flag pointer instead
          uintptr_t flush_flag_tmp;
          std::memcpy(&flush_flag_tmp, read_pos, sizeof(uintptr_t));
          transit_event->set_flush_flag(reinterpret_cast<std::atomic<bool>*>(flush_flag_tmp));
          read_pos += sizeof(uintptr_t);
          break;
        }
        case MacroMetadata::Event::LoggerRemovalRequest:
        {
          // Removal waits for this request, so the logger still owns its name.
          uintptr_t logger_removal_flag_tmp;
          std::memcpy(&logger_removal_flag_tmp, read_pos, sizeof(uintptr_t));
          read_pos += sizeof(uintptr_t);

          _logger_removal_flags.emplace(transit_event->logger_base->get_logger_name(),
                                        reinterpret_cast<std::atomic<bool>*>(logger_removal_flag_tmp));
          break;
        }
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

    thread_context->_transit_event_buffer->push_back();
    return true;
  }

  /**
   * Writes the cached events in timestamp order, and reads on the way the queues that can hold an
   * older record, see has_pending_events_for_caching_when_transit_event_buffer_empty()
   *
   * A read that leaves a record waiting for the grace period limits the rest of the batch to the
   * events up to its cutoff, see _grace_timestamp_limit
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
    _grace_timestamp_limit = (std::numeric_limits<uint64_t>::max)();
    _batch_reads_left = max_events;
    size_t processed_events{0};

    // We need to be cautious because there are log messages in the lock-free queues that have
    // not yet been cached in the transit event buffer. Logging only the cached messages can
    // result in out-of-order log entries, as messages with lower timestamps in the queue might
    // be missed.
    while ((processed_events < max_events) &&
           !has_pending_events_for_caching_when_transit_event_buffer_empty(apply_grace_period))
    {
      if (!_process_lowest_timestamp_transit_event<true>())
      {
        // A batch holds every record newer than a deferred head, which after the wall clock
        // steps back can be all of them. The next poll tries one event, which can release them
        _batch_reads_left = 0;
        break;
      }
      ++processed_events;
    }

    // With reads left, a batch that wrote its event budget continues below the soft
    // limit to avoid scanning every queue per event. With no reads left, including after a
    // refill or a stop for the grace period, _poll() tries one event at a time until one is
    // written without an MDC read limit or no cached record is left.
    _batch_interrupted = ((processed_events == max_events) || (_batch_reads_left == 0)) &&
      !_thread_contexts_with_cached_transit_events.empty();
  }

  /**
   * A thread with cached transit events and the timestamp of its oldest one. A read adds events
   * after it, and only _process_lowest_timestamp_transit_event() removes it, so it is updated there
   */
  struct CachedThreadContext
  {
    uint64_t front_timestamp;
    ThreadContext* thread_context;
  };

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
   * the lowest such cutoff, see _grace_timestamp_limit.
   *
   * Threads that keep starting to log, each with a record or an MDC value that is slow to format,
   * could keep these reads going for as long as they do. A batch that has read as many queues as
   * it may write events ends instead, and the next poll reads the queues.
   * @param apply_grace_period false to read the records that are still within
   * log_timestamp_ordering_grace_period as well
   * @return true to end the batch, when a queue keeps a record that could not be read, e.g. after
   * an allocation failure, when a queue grows during a full read of MDC updates, or when
   * the batch has no reads left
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
   * Read the queue once for this batch. Even a read of only MDC updates costs one read.
   * @param consumed set to true if the read took any records from the queue
   * @return true if the thread now has a cached event or a head waiting for the grace period
   */
  QUILL_NODISCARD bool _batch_read_frontend_queue(ThreadContext& thread_context,
                                                  BatchReads const& reads, bool& consumed)
  {
    bool head_deferred{false};
    size_t const bytes_read_before = _queue_bytes_read(thread_context);

    size_t const cached_transit_events_count = thread_context.has_unbounded_queue_type()
      ? _read_and_decode_frontend_queue(thread_context.get_spsc_queue_union().unbounded_spsc_queue,
                                        &thread_context, reads.ts_now, reads.steady_ts_now, head_deferred)
      : _read_and_decode_frontend_queue(thread_context.get_spsc_queue_union().bounded_spsc_queue,
                                        &thread_context, reads.ts_now, reads.steady_ts_now, head_deferred);

    // Reaching a deferred head before taking any records leaves the read budget intact.
    consumed = _queue_bytes_read(thread_context) != bytes_read_before;
    if (consumed)
    {
      --_batch_reads_left;
    }

    if (head_deferred)
    {
      // The records left in its queue are newer than the cutoff, also when the read cached some
      // before them, so the events up to the cutoff are written first
      _grace_timestamp_limit = (std::min)(_grace_timestamp_limit, reads.ts_now);
    }

    if (cached_transit_events_count != 0)
    {
      _add_thread_context_with_cached_events(thread_context);
    }

    // A deferred head stays in the queue until the next poll.
    return (cached_transit_events_count != 0) || head_deferred;
  }

  /**
   * Accounts for a thread context in the current batch. A thread with cached events is skipped,
   * one with records in its queue is read, and a valid one with an empty queue is watched. An
   * exited thread with an empty queue cannot get records any more.
   * @return false if the queue still has data after a failed read, a refill during a read
   * of only MDC updates, or the last read allowed in the batch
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
      if (!reads.cutoffs_sampled)
      {
        auto const [ts_now, steady_ts_now] = _grace_period_cutoffs(reads.apply_grace_period);
        reads.ts_now = ts_now;
        reads.steady_ts_now = steady_ts_now;
        reads.cutoffs_sampled = true;
      }

      reads.look_again = true;

      // MDC updates may span several reads. Only keep reading this queue while
      // its producer has not added work since the start of the check.
      size_t const published = is_valid ? _queue_bytes_written(thread_context) : 0;
      for (;;)
      {
        if (_batch_reads_left == 0)
        {
          // A remaining record may be older than the next cached event.
          return false;
        }

        bool consumed{false};
        if (_batch_read_frontend_queue(thread_context, reads, consumed))
        {
          return true;
        }

        if (_is_queue_empty(thread_context))
        {
          break;
        }

        // End the batch on a failed read or a refill. Otherwise stop() can wait
        // for a busy producer to use up the batch's entire read budget.
        if (!consumed)
        {
          return false;
        }

        if (is_valid && (_queue_bytes_written(thread_context) != published))
        {
          // Give the next poll the same chance to write as after exhausting the budget.
          _batch_reads_left = 0;
          return false;
        }
      }
    }

    if (is_valid)
    {
      _batch_idle_thread_contexts.push_back(&thread_context);
    }

    return true;
  }

  /** Adds a thread with cached events to _thread_contexts_with_cached_transit_events */
  void _add_thread_context_with_cached_events(ThreadContext& thread_context)
  {
    _thread_contexts_with_cached_transit_events.push_back(CachedThreadContext{
      thread_context._transit_event_buffer->front()->timestamp, &thread_context});
  }

  QUILL_NODISCARD static bool _is_queue_empty(ThreadContext& thread_context) noexcept
  {
    return thread_context.has_unbounded_queue_type()
      ? thread_context.get_spsc_queue_union().unbounded_spsc_queue.empty()
      : thread_context.get_spsc_queue_union().bounded_spsc_queue.empty();
  }

  /** @return the bytes published to the thread's queue so far, a count that wraps */
  QUILL_NODISCARD static size_t _queue_bytes_written(ThreadContext const& thread_context) noexcept
  {
    return thread_context.has_unbounded_queue_type()
      ? thread_context.get_spsc_queue_union().unbounded_spsc_queue.bytes_written()
      : thread_context.get_spsc_queue_union().bounded_spsc_queue.bytes_written();
  }

  /** @return the bytes that were read from the queue of the thread so far, a count that wraps */
  QUILL_NODISCARD static size_t _queue_bytes_read(ThreadContext const& thread_context) noexcept
  {
    return thread_context.has_unbounded_queue_type()
      ? thread_context.get_spsc_queue_union().unbounded_spsc_queue.bytes_read()
      : thread_context.get_spsc_queue_union().bounded_spsc_queue.bytes_read();
  }

  /** Pick the thread with the earliest eligible event, respecting deferred queue heads. */
  template <bool InBatch>
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT CachedThreadContext* _select_next_thread() noexcept
  {
    if (_thread_contexts_with_cached_transit_events.empty())
    {
      return nullptr;
    }

    // Get the lowest timestamp. Only the threads with cached events are compared, so that the
    // cost of an event does not grow with the number of the threads that are not logging. The
    // timestamp of the oldest event of each is kept next to it, so the comparison reads one array.
    // Which thread is oldest changes from one event to the next when several threads log, so the
    // oldest entry is selected with conditional expressions, which the compiler can turn into
    // conditional moves instead of an often mispredicted branch. The first of equal timestamps is kept
    CachedThreadContext* const first = _thread_contexts_with_cached_transit_events.data();
    CachedThreadContext* const end = first + _thread_contexts_with_cached_transit_events.size();
    CachedThreadContext* oldest{first};
    uint64_t min_ts{oldest->front_timestamp};

    for (CachedThreadContext* it = first + 1; it != end; ++it)
    {
      uint64_t const timestamp = it->front_timestamp;
      oldest = (timestamp < min_ts) ? it : oldest;
      min_ts = (timestamp < min_ts) ? timestamp : min_ts;
    }

    if (QUILL_UNLIKELY(min_ts > _grace_timestamp_limit))
    {
      // An ordinary poll holds back only records within a grace period of the waiting head.
      // A larger gap puts the released record ahead of wall time, e.g. after a clock step.
      // Waiting for the clock to catch up would defeat the steady deadline.
      uint64_t const grace_ns =
        static_cast<uint64_t>(_options.log_timestamp_ordering_grace_period.count()) * 1'000u;
      bool const hold = InBatch || ((min_ts - _grace_timestamp_limit) <= grace_ns);
      if (hold)
      {
        return _find_oldest_custom_epoch_clock_event();
      }
    }

    return oldest;
  }

  /**
   * Processes the cached transit event with the minimum timestamp.
   * @tparam InBatch A batch rechecks queues without cached events and observes the grace cutoff.
   * A single-event poll checks for earlier deferred records and unfinished reads.
   * @return false when there is no eligible cached event
   */
  template <bool InBatch>
  QUILL_ATTRIBUTE_HOT bool _process_lowest_timestamp_transit_event()
  {
    CachedThreadContext* const oldest = _select_next_thread<InBatch>();
    if (!oldest)
    {
      return false;
    }

    ThreadContext* thread_context = oldest->thread_context;
    TransitEvent* transit_event = thread_context->_transit_event_buffer->front();

    if constexpr (!InBatch)
    {
      // A scan or recheck interrupted at an MDC update can still hide an earlier record.
      if (QUILL_UNLIKELY(_stopping_without_drain()))
      {
        return false;
      }

      if (QUILL_UNLIKELY(_read_limit.has_value()))
      {
        bool const comparable = !_read_limit->mixed_clocks &&
          _same_clock(*transit_event->logger_base, _read_limit->clock_source, _read_limit->user_clock);
        if (!comparable || (transit_event->timestamp > _read_limit->timestamp))
        {
          // After a clock step each poll could otherwise wait behind another worker's MDC.
          // On the same clock a recheck can stop once _mdc_read_bound() reaches the candidate. It
          // can only need a further recheck if selection changes clocks, which clears the limit
          // unconditionally.
          _recheck_frontend_queues(comparable ? transit_event : nullptr);
          return _process_lowest_timestamp_transit_event<false>();
        }
      }
    }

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
      transit_event->extra_data->mdc.reset();
    }

    // Reset event_payload only in the branches of _process_transit_event
    // where it is actually populated, rather than unconditionally here. This keeps the common
    // Log path free of an extra variant assignment.

    thread_context->_transit_event_buffer->pop_front();

    // The event that followed is now the oldest of the thread. Processing an event does not add
    // events to the buffer, so it is where it was
    if (QUILL_UNLIKELY(!next_event))
    {
      auto const index = oldest - _thread_contexts_with_cached_transit_events.data();
      _thread_contexts_with_cached_transit_events.erase(
        _thread_contexts_with_cached_transit_events.begin() + index);

      // Records still in its queue can be older than the next cached event
      _batch_drained_thread_context = thread_context;
    }
    else
    {
      oldest->front_timestamp = next_event->timestamp;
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

        // Write the triggering record before the stored backtrace.
        if (QUILL_UNLIKELY(transit_event.log_level() >= transit_event.logger_base->_backtrace_flush_level))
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
          // the transit events are reused. transit_event is the front() of the thread's buffer
          transit_event.logger_base->_backtrace_storage->store(
            transit_event, thread_context._transit_event_buffer->stores_front_metadata(),
            thread_context.thread_id(), thread_context.thread_name());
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
      auto const config = std::get<TransitEvent::BacktraceConfig>(transit_event.event_payload);
      transit_event.reset_payload();

      if (!transit_event.logger_base->_backtrace_storage)
      {
        // Lazy BacktraceStorage creation
        transit_event.logger_base->_backtrace_storage = std::make_shared<BacktraceStorage>();
      }

      transit_event.logger_base->_backtrace_storage->set_capacity(config.capacity);
      transit_event.logger_base->_backtrace_flush_level = config.flush_level;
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
      // Metric decoding sets the payload before this event can be processed.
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

  /**
   * The events of a custom clock of epoch time, e.g. the time of a simulation, never wait for the
   * grace period, and their timestamps are not ordered with those of other clocks. A batch limited
   * to the events up to a cutoff of system time, see _grace_timestamp_limit, still writes them: the
   * oldest event of a thread is taken only, so the order of each thread is kept.
   * @return the thread with the oldest such event first in its cache, or nullptr
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE CachedThreadContext* _find_oldest_custom_epoch_clock_event() noexcept
  {
    CachedThreadContext* oldest{nullptr};

    for (CachedThreadContext& cached : _thread_contexts_with_cached_transit_events)
    {
      if (_has_custom_epoch_clock(*cached.thread_context->_transit_event_buffer->front()) &&
          (!oldest || (cached.front_timestamp < oldest->front_timestamp)))
      {
        oldest = &cached;
      }
    }

    return oldest;
  }

  /***/
  QUILL_NODISCARD static bool _has_custom_epoch_clock(TransitEvent const& transit_event) noexcept
  {
    LoggerBase const& logger_base = *transit_event.logger_base;
    return (logger_base._clock_source == ClockSourceType::User) &&
      (logger_base._timestamp_type == TimestampType::EpochNanoseconds);
  }

  /** Checks regular output records after selection, leaving the transit buffers in timestamp order. */
  QUILL_ATTRIBUTE_HOT void _check_output_timestamp_order(TransitEvent& transit_event)
  {
    // A simulation can use an arbitrary epoch while another logger in the same process uses wall
    // time, so the timestamps of custom epoch clocks are not compared with the other ones. Custom
    // wall clocks use the normal timeline.
    bool const has_custom_epoch_clock = _has_custom_epoch_clock(transit_event);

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

    if (late_us >= 1'000'000u)
    {
      // The clock was set back, which no grace period repairs. Compare the next records with its new time
      _last_output_timestamp -= late_ns;
      return;
    }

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
        [&transit_event](LoggerBase* other_logger)
        {
          if (other_logger->_pattern_formatter &&
              (other_logger->_pattern_formatter->get_options() == transit_event.logger_base->_pattern_formatter_options))
          {
            // hold a copy of the shared_ptr of the same formatter
            transit_event.logger_base->_pattern_formatter = other_logger->_pattern_formatter;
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
    record.unquoted_named_args = record.named_args ? transit_event.extra_data->unquoted_named_args : 0;
    record.log_message = transit_event.formatted_msg;
    auto const* mdc = transit_event.mdc();
    record.mdc = mdc ? std::string_view{mdc->formatted} : std::string_view{};
    record.mdc_fields = mdc ? &mdc->fields : nullptr;

    LoggerBase& logger_base = *transit_event.logger_base;

    if (QUILL_LIKELY(logger_base._encoded_args == LoggerBase::EncodedArgs::Unused))
    {
      _write_log_statement<false>(logger_base, record);
      return;
    }

    bool const has_message =
      !_encodes_args(logger_base, *transit_event.macro_metadata) || _split_encoded_args(record);

    _write_log_statement<true>(logger_base, record, has_message);
    record.encoded_args = std::string_view{};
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
   * @param has_message false for a record that _encode_args_only() stored
   */
  template <bool uses_encoded_args>
  QUILL_ATTRIBUTE_HOT void _write_log_statement(LoggerBase const& logger_base, LogRecord& record,
                                                QUILL_MAYBE_UNUSED bool has_message = true)
  {
    std::string_view default_log_statement;

    // Process each sink with the appropriate formatting and filtering
    for (auto& sink : logger_base._sinks)
    {
      if (QUILL_UNLIKELY(record.log_level < sink->_log_level.load(std::memory_order_relaxed)))
      {
        continue;
      }

      if constexpr (uses_encoded_args)
      {
        if (sink->_args_encoder && (!has_message || !sink->_has_user_filters()))
        {
          _run_guarded([&]() { _write_encoded_args(*sink, record); });
          continue;
        }

        if (!has_message)
        {
          // The log level of the sink was lowered after the record was read
          continue;
        }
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
          if (!sink->_has_user_filters() || sink->_apply_all_user_filters(record))
          {
            // Forward the message using the computed log statement that passed the filter
            sink->write_log(record);

            if (record.log_level >= sink->_flush_level.load(std::memory_order_relaxed))
            {
              _flush_after_record(*sink);
            }
          }
        });
    }
  }

  /** Writes a record to a sink that reads its arguments and not the statement, which is not formatted */
  static void _write_encoded_args(Sink& sink, LogRecord& record)
  {
    record.log_statement = std::string_view{};
    sink.write_log(record);

    if (record.log_level >= sink._flush_level.load(std::memory_order_relaxed))
    {
      _flush_after_record(sink);
    }
  }

  /** Not inlined into the function above, which writes each record and would get slower */
  QUILL_NOINLINE QUILL_ATTRIBUTE_COLD static void _flush_after_record(Sink& sink)
  {
    sink.flush_sink(SinkFlushReason::AfterRecord);
  }

  /** @return true if a thread has dropped an event or waited for space since the last report */
  QUILL_NODISCARD bool _has_failed_events() const noexcept
  {
    return std::any_of(_active_thread_contexts_cache.begin(), _active_thread_contexts_cache.end(),
                       [](ThreadContext const* thread_context)
                       { return thread_context->has_failed_events(); });
  }

  /**
   * Check for dropped or blocked events
   * @param retiring_context check only this context before retirement, or all contexts when null
   * @param periodic report at most once per second, from a poll of the busy or the idle worker
   */
  QUILL_ATTRIBUTE_HOT void _check_failure_counter(ThreadContext* retiring_context = nullptr, bool periodic = false)
  {
    if (!_options.error_notifier)
    {
      return;
    }

    if (periodic && (std::chrono::steady_clock::now() < _next_failure_report))
    {
      return;
    }

    // Not _notify_error(), which skips a repeated message: a count that is equal to the previous
    // one is another number of events
    auto const report = [this, periodic](std::string const& message)
    {
      // Only a report starts the wait. After a check that finds nothing, the worker can sleep for
      // longer than a second
      if (periodic)
      {
        _next_failure_report = std::chrono::steady_clock::now() + std::chrono::seconds{1};
      }

      _invoke_error_notifier(_options.error_notifier, message);
    };

    auto const notify_failures = [&report](ThreadContext* thread_context)
    {
      size_t const oversized_drop_cnt = thread_context->get_and_reset_oversized_drop_counter();

      if (QUILL_UNLIKELY(oversized_drop_cnt > 0))
      {
        report(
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
            report(
              fmtquill::format("{} Quill INFO: Reached the maximum configured "
                               "unbounded queue capacity, or could not allocate a "
                               "larger queue, and dropped {} events from thread {}",
                               timestamp, failed_events_cnt, thread_context->thread_id()));
          }
          else
          {
            report(fmtquill::format("{} Quill INFO: Dropped {} events from thread {}", timestamp,
                                    failed_events_cnt, thread_context->thread_id()));
          }
        }
        else if (thread_context->has_blocking_queue())
        {
          if (thread_context->has_unbounded_queue_type())
          {
            report(fmtquill::format(
              "{} Quill INFO: Reached the maximum configured unbounded queue capacity, or could "
              "not allocate a larger queue, and experienced {} blocking occurrences on thread {}",
              timestamp, failed_events_cnt, thread_context->thread_id()));
          }
          else
          {
            report(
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
    // The reader can switch to an empty node, e.g. one of shrink_thread_local_queue() that the
    // next record did not fit, while a later node holds the records. They are read now, as they
    // can be older than the events of other threads
    for (;;)
    {
      auto const read_result = frontend_queue.prepare_read();

      if (!read_result.allocation)
      {
        return read_result.read_pos;
      }

      _on_queue_switch(read_result, *thread_context);

      if (read_result.read_pos)
      {
        return read_result.read_pos;
      }
    }
  }

  /** Keep the allocation notice and shrink handling off the path of every queue read. */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _on_queue_switch(UnboundedSPSCQueue::ReadResult const& read_result,
                                                            ThreadContext& thread_context)
  {
    if (read_result.new_capacity < read_result.previous_capacity)
    {
      // An explicit queue shrink also requests a smaller transit buffer.
      thread_context._transit_event_buffer->request_shrink();
    }

    if (_options.error_notifier)
    {
      _notify_error(
        fmtquill::format("{} Quill INFO: Allocated a new SPSC queue with a capacity of {} KiB "
                         "(previously {} KiB) from thread {}",
                         _get_local_time_str(), (read_result.new_capacity / 1024),
                         (read_result.previous_capacity / 1024), thread_context.thread_id()));
    }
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
        _rdtsc_clock.load(std::memory_order_relaxed)->resync_when_idle();
        _last_rdtsc_resync_time = now;
      }
    }
  }

  /**
   * @param include_invalidated_loggers true to also flush the sinks that only loggers that wait
   * to be removed have
   * @return false if the last flush was too recent to flush again
   */
  QUILL_ATTRIBUTE_HOT bool _flush_and_run_active_sinks(bool run_periodic_tasks,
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

    return should_flush_sinks;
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
      [this](LoggerBase* logger_base)
      {
        bool const is_valid_logger = logger_base->is_valid_logger();

        for (std::shared_ptr<Sink> const& sink : logger_base->_sinks)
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
      [&loggers_pending_removal](LoggerBase const* logger_base)
      {
        if (!logger_base->is_valid_logger())
        {
          loggers_pending_removal.push_back(logger_base);
        }

        return false;
      });

    std::sort(loggers_pending_removal.begin(), loggers_pending_removal.end());

    // After the loggers were looked at, for the queue of a thread that has just started
    _mark_logged_records();

    _loggers_pending_removal.swap(loggers_pending_removal);
  }

  /**
   * Marks the end of the queue of each thread: the records before it are the ones that the threads
   * have logged so far. Removing loggers waits until they are processed, see
   * _has_processed_marked_records(), and answering a signal handler writes them, see
   * _write_marked_records(). Neither waits for empty queues: the threads can keep logging in the
   * meantime, which never leaves every queue empty at the same moment
   * @param only_thread marks only this thread, the others keep their marks. nullptr marks them all
   */
  void _mark_logged_records(ThreadContext const* only_thread = nullptr)
  {
    // For the queue of a thread that has just started
    _update_active_thread_contexts_cache();

    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      if (!only_thread || (thread_context == only_thread))
      {
        thread_context->_marked_records_target = _queue_bytes_written(*thread_context);
      }
    }

    _marked_records_in_queues = true;
  }

  /** @return true when a count that wraps around is not behind `target` */
  QUILL_NODISCARD static bool _has_reached(size_t count, size_t target) noexcept
  {
    return static_cast<std::ptrdiff_t>(count - target) >= 0;
  }

  /** The queues have reached their marks. Wait only for the events cached so far. */
  QUILL_ATTRIBUTE_COLD void _mark_cached_records() noexcept
  {
    for (ThreadContext* thread_context : _active_thread_contexts_cache)
    {
      thread_context->_marked_records_target = thread_context->_transit_event_buffer->popped_events() +
        thread_context->_transit_event_buffer->size();
    }

    _marked_records_in_queues = false;
  }

  /**
   * @return true when the records that were logged before _mark_logged_records() are processed:
   * first they are read from the queues, and then the events that are cached by then are processed
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD bool _has_processed_marked_records() noexcept
  {
    if (_marked_records_in_queues)
    {
      for (ThreadContext const* thread_context : _active_thread_contexts_cache)
      {
        if (!_has_reached(_queue_bytes_read(*thread_context), thread_context->_marked_records_target))
        {
          return false;
        }
      }

      _mark_cached_records();
    }

    for (ThreadContext const* thread_context : _active_thread_contexts_cache)
    {
      if (!_has_reached(thread_context->_transit_event_buffer->popped_events(), thread_context->_marked_records_target))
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

      if (!_has_processed_marked_records())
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
        [this, &loggers_pending_removal](LoggerBase const* logger_base)
        {
          // The records of a logger that _start_logger_removal() has seen are processed. For
          // any other logger, recheck under the manager lock before detaching it
          return std::binary_search(loggers_pending_removal.begin(), loggers_pending_removal.end(), logger_base) ||
            _check_frontend_queues_and_cached_transit_events_empty();
        },
        _removed_loggers);

      if (!sinks_already_flushed)
      {
        // Flush after detaching: an error notifier may log without delaying removal again.
        for (auto const& removed_logger : loggers_to_destroy)
        {
          for (auto const& sink : removed_logger->_sinks)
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

  /** Return false to leave the update in the queue, always before decoding its arguments. */
  QUILL_NODISCARD bool _apply_mdc_event(ThreadContext& thread_context, MacroMetadata::Event event,
                                        FormatArgsDecoder format_args_decoder, std::byte*& read_pos)
  {
    // An MDC-only backlog can span many queue nodes. Leave this update and
    // its arguments in the queue for the next start.
    if (QUILL_UNLIKELY(_stopping_without_drain()))
    {
      return false;
    }

    // Save before decoding so even a failed decoder or formatter has a matching pop.
    // With no previous context the pop simply clears the MDC.
    if (event == MacroMetadata::Event::MdcPush && thread_context._backend_mdc_state)
    {
      QUILL_TRY { thread_context._backend_mdc_state->push(); }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        _notify_current_exception();
        return false;
      }
#endif
    }

    // Once the arguments are decoded, a failure is reported and the record is not read again:
    // decoding it again would read objects that were moved out of the queue
    if (event == MacroMetadata::Event::MdcSet || event == MacroMetadata::Event::MdcPush)
    {
      if (!_decode_args(format_args_decoder, read_pos))
      {
        return true;
      }

      QUILL_ASSERT((_format_args_store.size() % 2) == 0,
                   "MdcSet decoded argument count mismatch in BackendWorker::_apply_mdc_event()");

      _run_guarded(
        [&]()
        {
          if (!thread_context._backend_mdc_state)
          {
            thread_context._backend_mdc_state = std::make_shared<BackendMdcState>();
          }

          BackendMdcState& mdc_state = *thread_context._backend_mdc_state;
          auto const field_count = static_cast<uint32_t>(_format_args_store.size() / 2);

          _mdc_fields.clear();
          _mdc_fields.reserve(field_count);

          for (uint32_t i = 0; i < field_count; ++i)
          {
            int const key_index = static_cast<int>(i * 2u);
            _mdc_fields.emplace_back(_format_arg_as_string(key_index), _format_arg_as_string(key_index + 1));

            if (_options.check_printable_char)
            {
              sanitize_non_printable_chars(_mdc_fields.back().second, _printable_chars);
            }
          }

          for (auto const& [key, value] : _mdc_fields)
          {
            mdc_state.set(key, value);
          }

          mdc_state.rebuild_formatted_mdc(_options.mdc_format);
        });
    }
    else if (event == MacroMetadata::Event::MdcErase)
    {
      if (!_decode_args(format_args_decoder, read_pos))
      {
        return true;
      }

      QUILL_ASSERT(_format_args_store.size() >= 1,
                   "MdcErase decoded argument count mismatch in BackendWorker::_apply_mdc_event()");

      if (!thread_context._backend_mdc_state)
      {
        return true;
      }

      _run_guarded(
        [&]()
        {
          _mdc_keys.clear();
          _mdc_keys.reserve(static_cast<size_t>(_format_args_store.size()));

          for (int i = 0; i < _format_args_store.size(); ++i)
          {
            _mdc_keys.emplace_back(_format_arg_as_string(i));
          }

          for (std::string const& key : _mdc_keys)
          {
            thread_context._backend_mdc_state->erase(key);
          }

          if (thread_context._backend_mdc_state->empty() && !thread_context._backend_mdc_state->scoped())
          {
            thread_context._backend_mdc_state.reset();
          }
          else
          {
            thread_context._backend_mdc_state->rebuild_formatted_mdc(_options.mdc_format);
          }
        });
    }
    else if (event == MacroMetadata::Event::MdcClear || event == MacroMetadata::Event::MdcPop)
    {
      auto& state = thread_context._backend_mdc_state;
      if (!state || !state->scoped())
      {
        state.reset();
        return true;
      }
      if (event == MacroMetadata::Event::MdcPop)
      {
        state->pop();
      }
      else
      {
        state->clear();
      }
      _run_guarded([&]() { state->rebuild_formatted_mdc(_options.mdc_format); });
    }
    return true;
  }

  void _set_transit_event_mdc(ThreadContext const& thread_context, TransitEvent* transit_event)
  {
    if (thread_context._backend_mdc_state && thread_context._backend_mdc_state->snapshot())
    {
      transit_event->ensure_extra_data();
      transit_event->extra_data->mdc = thread_context._backend_mdc_state->snapshot();
    }
  }

  /**
   * Formats the value of each named argument. The values are sanitized after the message is built
   * from them, see _sanitize_named_arg_values()
   * @return true if the message can be built from the values: each named argument has its value,
   * and no argument is formatted by a formatter of its own. The message of such an argument is
   * formatted from the arguments, as fmt formats it.
   */
  bool _populate_formatted_named_args(TransitEvent* transit_event,
                                      std::vector<std::pair<std::string, std::string>> const& arg_names)
  {
    transit_event->ensure_extra_data();

    auto* named_args = &transit_event->extra_data->named_args;
    transit_event->extra_data->unquoted_named_args = 0;

    if (arg_names.empty())
    {
      named_args->clear();
      return false;
    }

    bool const is_rate_limited = transit_event->macro_metadata->is_rate_limited();
    QUILL_ASSERT(!is_rate_limited || (_format_args_store.size() > 0),
                 "A rate-limited log event must contain its occurrence count");
    size_t const user_arg_count =
      static_cast<size_t>(_format_args_store.size()) - static_cast<size_t>(is_rate_limited);

    set_named_arg_names(*named_args, arg_names, user_arg_count, is_rate_limited);

    // Then populate all the values of each arg
    bool values_formatted{false};

    QUILL_TRY
    {
      format_named_arg_values(arg_names, *named_args, _format_args_store, user_arg_count, _named_arg_value_buffer);
      transit_event->extra_data->unquoted_named_args = get_unquoted_named_args(
        *named_args, arg_names, static_cast<size_t>(_format_args_store.size()),
        [this](size_t i)
        {
          auto const type = _format_args_store.data()[i].type();
          return fmtquill::detail::is_arithmetic_type(type) && (type != fmtquill::detail::type::char_type);
        });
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
    if (_options.check_printable_char && _format_args_store.has_string_related_type())
    {
      sanitize_named_arg_values(transit_event->extra_data->named_args,
                                transit_event->extra_data->unquoted_named_args, _printable_chars);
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
   * @return true if the message was sanitized for non-printable characters or formatting failed
   */
  QUILL_ATTRIBUTE_HOT bool _populate_formatted_log_message(TransitEvent* transit_event,
                                                           fmtquill::detail::buffer<char>& formatted_msg,
                                                           char const* message_format, size_t message_format_size,
                                                           NamedArgsTemplate const* named_args_template)
  {
    formatted_msg.clear();

    bool const is_rate_limited = transit_event->macro_metadata->is_rate_limited();
    QUILL_ASSERT(!is_rate_limited || (_format_args_store.size() > 0),
                 "A rate-limited log event must contain its occurrence count");
    int const user_arg_count = _format_args_store.size() - static_cast<int>(is_rate_limited);

    // The message is checked for non-printable characters when an argument is a string, a
    // character or of a user-defined type
    bool check_printable = _options.check_printable_char && _format_args_store.has_string_related_type();

    bool sanitized{false};
    QUILL_TRY
    {
      if (named_args_template)
      {
        named_args_template->build_from_values(formatted_msg, transit_event->extra_data->named_args);
      }
      else if (transit_event->macro_metadata->has_only_empty_fields())
      {
        // The metadata describes message_format: only the one of named args, which it does not
        // flag, is rewritten.
        //
        // The message needs no check when the check accepts printable ASCII and each byte of the
        // message is one: the bytes of the format string are, and so are those that "{}" writes
        // for a number, a bool or a pointer. A string or a character argument is checked as it is
        // written. The output of a user-defined type is known only once formatted, so its message
        // is checked whole
        bool const check_arguments = check_printable && _printable_chars.printable_ascii &&
          transit_event->macro_metadata->has_printable_ascii_format() &&
          !_format_args_store.has_custom_type();

        bool has_non_printable_argument{false};
        _format_empty_fields(formatted_msg, message_format, message_format_size, user_arg_count,
                             check_arguments ? &_printable_chars : nullptr, has_non_printable_argument);

        // Not an if statement, which costs GCC 14 about 5% more instructions on a message that is
        // then checked whole
        check_printable = check_printable && (!check_arguments || has_non_printable_argument);
      }
      else
      {
        fmtquill::vformat_to(
          std::back_inserter(formatted_msg), fmtquill::string_view{message_format, message_format_size},
          fmtquill::basic_format_args<fmtquill::format_context>{_format_args_store.data(), user_arg_count});
      }

      if (check_printable)
      {
        sanitized = sanitize_non_printable_chars(formatted_msg, _printable_chars);
      }

      if (is_rate_limited)
      {
        fmtquill::vformat_to(std::back_inserter(formatted_msg), " ({}x)",
                             fmtquill::basic_format_args<fmtquill::format_context>{
                               _format_args_store.data() + user_arg_count, 1});
      }
      return sanitized;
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
    return true;
  }

  /**
   * Writes the argument of a "{}" field as fmt's default_arg_formatter does. A string or a
   * character is appended here, which costs less than fmt's appender, and the other types go to
   * fmt. The store holds a C string as a std::string, which comes here as a string
   */
  struct EmptyFieldWriter
  {
    void operator()(fmtquill::basic_string_view<char> value) const
    {
      append_to_buffer(out, std::string_view{value.data(), value.size()});

      if (printable_chars &&
          printable_chars->contains_non_printable(std::string_view{value.data(), value.size()}))
      {
        has_non_printable = true;
      }
    }

    void operator()(char value) const
    {
      out.push_back(value);

      if (printable_chars && !printable_chars->printable[static_cast<unsigned char>(value)])
      {
        has_non_printable = true;
      }
    }

    template <typename T>
    void operator()(T value) const
    {
      fmtquill::detail::default_arg_formatter<char>{fmtquill::appender{out}}(value);
    }

    fmtquill::detail::buffer<char>& out;
    PrintableChars const* printable_chars; /** Checks the strings and the characters if not nullptr */
    bool& has_non_printable;               /** Set when one of them has a non-printable character */
  };

  /**
   * Formats a message whose fields are all "{}" as vformat_to() does, without parsing the text
   * between them one byte at a time: each argument is formatted with the formatter of "{}". A
   * message with more fields than arguments reports the error of vformat_to(). With
   * `printable_chars`, `has_non_printable` is set when a string or a character argument has a
   * non-printable character
   */
  void _format_empty_fields(fmtquill::detail::buffer<char>& formatted_msg, char const* message_format,
                            size_t message_format_size, int user_arg_count,
                            PrintableChars const* printable_chars, bool& has_non_printable)
  {
    char const* text = message_format;
    char const* const end = message_format + message_format_size;
    int arg_index{0};

    while (text != end)
    {
#if defined(_MSC_VER) && !defined(__clang__)
      // MSVC's std::find looks for a byte 32 at a time with AVX2, faster than its memchr()
      char const* const field = std::find(text, end, '{');
      if (field == end)
#else
      auto const* const field =
        static_cast<char const*>(std::memchr(text, '{', static_cast<size_t>(end - text)));
      if (!field)
#endif
      {
        append_to_buffer(formatted_msg, std::string_view{text, static_cast<size_t>(end - text)});
        return;
      }

      if (QUILL_UNLIKELY(arg_index == user_arg_count))
      {
        fmtquill::report_error("argument not found");
      }

      append_to_buffer(formatted_msg, std::string_view{text, static_cast<size_t>(field - text)});
      _format_args_store.data()[arg_index].visit(EmptyFieldWriter{formatted_msg, printable_chars, has_non_printable});

      // Past the "{}" field
      ++arg_index;
      text = field + 2;
    }
  }

  /** @return true if the record has arguments and a sink of its logger writes them encoded */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT static bool _encodes_args(LoggerBase& logger_base,
                                                                MacroMetadata const& macro_metadata) noexcept
  {
    if (QUILL_LIKELY(logger_base._encoded_args == LoggerBase::EncodedArgs::Unused))
    {
      return false;
    }

    if (QUILL_UNLIKELY(logger_base._encoded_args == LoggerBase::EncodedArgs::Unknown))
    {
      logger_base._encoded_args =
        _args_encoder(logger_base) ? LoggerBase::EncodedArgs::Used : LoggerBase::EncodedArgs::Unused;
    }

    return (logger_base._encoded_args == LoggerBase::EncodedArgs::Used) &&
      (!macro_metadata.has_no_braces() || macro_metadata.is_rate_limited());
  }

  /** @return the encoder of the first sink that has one. All of them write the same format */
  QUILL_NODISCARD static ArgsEncoder* _args_encoder(LoggerBase const& logger_base) noexcept
  {
    for (auto const& sink : logger_base._sinks)
    {
      if (sink->_args_encoder)
      {
        return sink->_args_encoder;
      }
    }

    return nullptr;
  }

  /**
   * Stores the encoded arguments of a record in place of its message, for a logger whose sinks do
   * not need the message of this record
   * @return false if the record needs its message
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT QUILL_NOINLINE bool _encode_args_only(
    ThreadContext const& thread_context, TransitEvent* transit_event,
    fmtquill::detail::buffer<char>& formatted_msg, bool is_dynamic_runtime_metadata)
  {
    LogLevel const log_level = transit_event->log_level();

    if (log_level == LogLevel::Backtrace)
    {
      // It can be stored for long, and the log levels of the sinks change until it is written
      return false;
    }

    for (auto const& sink : transit_event->logger_base->_sinks)
    {
      // The level of a sink can also be lowered between this check and the write of the record,
      // which must not pass its filters unread then
      bool const needs_message = sink->_args_encoder
        ? sink->_has_user_filters()
        : (log_level >= sink->_log_level.load(std::memory_order_relaxed));

      if (needs_message)
      {
        return false;
      }
    }

    QUILL_TRY
    {
      if (_try_encode_args(*transit_event, formatted_msg, is_dynamic_runtime_metadata))
      {
        _append_encoded_args_size(formatted_msg, formatted_msg.size(), false);
        _set_transit_event_mdc(thread_context, transit_event);
        return true;
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Building the message fails in the same way, and reports the error
    }
#endif

    formatted_msg.clear();
    return false;
  }

  /** Stores the encoded arguments of a record after its message, which the other sinks write */
  QUILL_NOINLINE void _append_encoded_args(TransitEvent const& transit_event,
                                           fmtquill::detail::buffer<char>& formatted_msg,
                                           bool is_dynamic_runtime_metadata)
  {
    size_t const message_size = formatted_msg.size();
    size_t encoded_args_size{0};

    QUILL_TRY
    {
      if (_try_encode_args(transit_event, formatted_msg, is_dynamic_runtime_metadata))
      {
        encoded_args_size = formatted_msg.size() - message_size;
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Without encoded arguments the sink writes the message, which has the error
    }
#endif

    QUILL_TRY
    {
      formatted_msg.try_resize(message_size + encoded_args_size);
      _append_encoded_args_size(formatted_msg, encoded_args_size, true);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // There is no memory for the size, which _split_encoded_args() needs
      formatted_msg.clear();
    }
#endif
  }

  /** @return false if the record needs its message, and `formatted_msg` can have a part of the arguments */
  QUILL_NODISCARD bool _try_encode_args(TransitEvent const& transit_event,
                                        fmtquill::detail::buffer<char>& formatted_msg, bool is_dynamic_runtime_metadata)
  {
    ArgsEncoder& args_encoder = *_args_encoder(*transit_event.logger_base);
    MacroMetadata const& macro_metadata = *transit_event.macro_metadata;
    std::string_view positional_format{macro_metadata.message_format(), macro_metadata.message_format_size()};

    if (macro_metadata.has_named_args() && args_encoder.needs_positional_format(_format_args_store))
    {
      if (is_dynamic_runtime_metadata)
      {
        process_named_args_format_message(positional_format, _runtime_named_format, _runtime_arg_names);
        positional_format = _runtime_named_format;
      }
      else
      {
        positional_format = _named_args_template_cache.get(macro_metadata.message_format()).format();
      }
    }

    return args_encoder.encode(formatted_msg, macro_metadata, positional_format, _format_args_store);
  }

  /** The size of the encoded arguments, and whether the message is before them, end the stored text */
  static void _append_encoded_args_size(fmtquill::detail::buffer<char>& formatted_msg,
                                        uint64_t encoded_args_size, bool has_message)
  {
    uint64_t const packed_size = (encoded_args_size << 1u) | static_cast<uint64_t>(has_message);
    size_t const size = formatted_msg.size();
    formatted_msg.try_resize(size + sizeof(packed_size));
    std::memcpy(formatted_msg.data() + size, &packed_size, sizeof(packed_size));
  }

  /**
   * Splits the text stored by the functions above
   * @return false if the record was stored without its message
   */
  QUILL_NODISCARD static bool _split_encoded_args(LogRecord& record) noexcept
  {
    std::string_view const stored = record.log_message;
    uint64_t packed_size;

    if (QUILL_UNLIKELY(stored.size() < sizeof(packed_size)))
    {
      // There was no memory for the size
      return true;
    }

    std::memcpy(&packed_size, stored.data() + stored.size() - sizeof(packed_size), sizeof(packed_size));

    auto const encoded_args_size = static_cast<size_t>(packed_size >> 1u);
    size_t const message_size = stored.size() - sizeof(packed_size) - encoded_args_size;
    record.encoded_args = stored.substr(message_size, encoded_args_size);
    record.log_message = stored.substr(0, message_size);
    return (packed_size & 1u) != 0;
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
      std::string const error = make_format_error_message(*transit_event->macro_metadata, error_description);

      formatted_msg.append(error.data(), error.data() + error.size());
      _notify_error(error);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL() {}
#endif
  }

  void _apply_runtime_metadata(std::byte*& read_pos, TransitEvent* transit_event, TransitEventBuffer& transit_event_buffer)
  {
    if (transit_event->macro_metadata->event() == MacroMetadata::Event::LogWithStaticRuntimeMetadata)
    {
      StaticRuntimeMetadata meta;
      std::memcpy(&meta, read_pos, sizeof(meta));
      read_pos += sizeof(meta);

      LogLevel const log_level = transit_event->macro_metadata->log_level();
      transit_event_buffer.set_back_static_runtime_metadata(meta, log_level);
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

private:
  friend class quill::ManualBackendWorker;

  /** Every queue record starts with four 64-bit words, see LoggerImpl::_encode_header() */
  static constexpr size_t header_size{4 * sizeof(uint64_t)};

  std::unique_ptr<RdtscClock> _rdtsc_clock_owner;
  std::unique_ptr<BackendWorkerLock> _backend_worker_lock;
  ThreadContextManager& _thread_context_manager = ThreadContextManager::instance();
  SinkManager& _sink_manager = SinkManager::instance();
  LoggerManager& _logger_manager = LoggerManager::instance();
  SignalHandlerFlushContext& _signal_handler_flush_context = SignalHandlerFlushContext::instance();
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
  std::string _runtime_named_format; /** The positional format of a macro-free named-args record */
  std::vector<std::pair<std::string, std::string>> _runtime_arg_names; /** Its names and specs */
  NamedArgsTemplateCache _named_args_template_cache; /** Named-args format strings, rewritten once */
  std::vector<MetricLabel> _dynamic_metric_labels;   /** Runtime metric label scratch storage */
  std::vector<std::string> _removed_loggers; /** Even an empty vector causes an allocation on Windows */
  std::vector<LoggerBase const*> _loggers_pending_removal; /** Sorted. The loggers that are removed when the records logged before their removal are processed */
  std::vector<ThreadContext*> _active_thread_contexts_cache;
  std::vector<CachedThreadContext> _thread_contexts_with_cached_transit_events; /** Subset of _active_thread_contexts_cache */
  std::vector<ThreadContext*> _batch_idle_thread_contexts; /** Valid threads with nothing cached or queued, looked at before each batch event */
  std::vector<ThreadContext*> _new_thread_contexts; /** Threads whose transit buffer was created since the last batch check */
  ThreadContext* _batch_drained_thread_context{nullptr}; /** Thread whose cached events ran out in the last batch event */
  std::optional<ReadLimit> _read_limit; /** Reset before each scan of all the queues, see _limit_poll_to() */
  // An ordinary scan remembers the oldest deferred head with no earlier cached event.
  // A batch rechecks the queues and instead keeps the lowest wall cutoff of a deferred read.
  // Custom epoch clocks have their own timeline and do not wait for the grace period.
  uint64_t _grace_timestamp_limit{(std::numeric_limits<uint64_t>::max)()};
  size_t _batch_reads_left{0}; /** The queue reads that the current batch can still take records with */
  uint32_t _busy_polls{0};
  bool _interrupt_mdc_reads_on_stop{false};
  bool _batch_full_check_needed{true};
  bool _batch_interrupted{false}; /** The last batch ended on a refill, the grace period or its budget with events left to write */
  std::vector<ActiveSink> _active_sinks_cache; /** The sinks of the loggers, see _update_active_sinks_cache() **/
  std::vector<std::pair<std::string, std::string>> _mdc_fields; /** MDC set scratch storage */
  std::vector<std::string> _mdc_keys;                           /** MDC erase scratch storage */
  std::unordered_map<std::string, std::atomic<bool>*> _logger_removal_flags; /** Maps logger names to atomic flags used for synchronizing remove_logger_blocking(). */
  fmtquill::memory_buffer _named_arg_value_buffer; /** Each named-arg value is formatted here first */
  std::string _process_id;                         /** Id of the current running process **/
  std::string _last_error_notification;
  std::chrono::steady_clock::time_point _last_rdtsc_resync_time;
  std::chrono::steady_clock::time_point _last_sink_flush_time;
  std::chrono::steady_clock::time_point _next_failure_report;
  std::chrono::steady_clock::time_point _next_error_notification_time{std::chrono::steady_clock::now()};
  std::atomic<uint32_t> _worker_thread_id{0};  /** cached backend worker thread id */
  std::atomic<bool> _is_worker_running{false}; /** The spawned backend thread status */
  std::atomic<bool> _has_worker_thread_exited{true}; /** Set to true when the backend thread completes its exit sequence */
  std::atomic<bool> _is_rdtsc_clock_config_valid{true}; /** Cached for concurrent clock conversions. */
  std::atomic<ForkState> _fork_state{ForkState::None}; /** See pause_for_fork() */
  bool _thread_context_cache_refresh_pending{false};
  bool _draining_shutdown_diagnostics{false};
  bool _marked_records_in_queues{false}; /** See _has_processed_marked_records() */

  alignas(QUILL_CACHE_LINE_ALIGNED) std::atomic<RdtscClock*> _rdtsc_clock{
    nullptr}; /** rdtsc clock if enabled, can be accessed by any thread **/
  alignas(QUILL_CACHE_LINE_ALIGNED) std::mutex _wake_up_mutex;
  std::condition_variable _wake_up_cv;
  bool _wake_up_flag{false};
  // Held by the thread in run_on_calling_thread(). Not a Spinlock: a sink can take long, and at the
  // end of a program with Quill in a DLL, Windows first ends the other threads. It then also ends a
  // process that waits for the mutex of such a thread, while a Spinlock would stay locked
  std::mutex _synchronous_mutex;
  RdtscClock::SystemTimeTsc _synchronous_clock_base; /** See RdtscClock::system_time_at() */
  std::atomic<uint64_t> _started_writes{0}; /** Of _write_logged_records(), which numbers them */
  std::atomic<uint64_t> _finished_write{0}; /** The last one that has written and flushed its records */
};

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(pop)
#endif

} // namespace detail

QUILL_END_NAMESPACE
