/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/core/QuillError.h"
#include "quill/core/ThreadContextManager.h"
#include "quill/core/ThreadPrimitives.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <cstdint>
  #include <memory>
  #include <string>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

/** Forward Declarations **/
QUILL_BEGIN_EXPORT

class Sink;
class PatternFormatter;
class UserClockSource;

QUILL_END_EXPORT

namespace detail
{
class BackendWorker;
class BacktraceStorage;
class LoggerManager;

/***/
class LoggerBase
{
public:
  /***/
  LoggerBase(std::string logger_name, std::vector<std::shared_ptr<Sink>> sinks,
             PatternFormatterOptions pattern_formatter_options, ClockSourceType clock_source,
             UserClockSource* clock, TimestampType timestamp_type)
    : _logger_name(static_cast<std::string&&>(logger_name)),
      _user_clock(clock),
      _clock_source(clock_source),
      _timestamp_type(timestamp_type),
      _pattern_formatter_options(static_cast<PatternFormatterOptions&&>(pattern_formatter_options))
  {
    for (auto const& sink : sinks)
    {
      if (QUILL_UNLIKELY(!sink))
      {
        QUILL_THROW(QuillError{"sink pointer is nullptr in LoggerBase constructor"});
      }
    }

    this->_sinks = static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks);
  }

  /***/
  LoggerBase(LoggerBase const&) = delete;
  LoggerBase& operator=(LoggerBase const&) = delete;

  /***/
  virtual ~LoggerBase() = default;

  /**
   * Returns the name of the logger.
   * @return A constant reference to the logger's name.
   */
  QUILL_NODISCARD std::string const& get_logger_name() const noexcept { return _logger_name; }

  /**
   * Returns the user-defined clock source.
   * @return A pointer to the constant UserClockSource object.
   */
  QUILL_NODISCARD UserClockSource* get_user_clock_source() const noexcept { return _user_clock; }

  /**
   * Returns the configured clock source. Supplied clock objects report User, whatever their
   * timestamp_type() is.
   */
  QUILL_NODISCARD ClockSourceType get_clock_source_type() const noexcept { return _clock_source; }

  /**
   * Returns the pattern formatter options.
   * @return A constant reference to the PatternFormatterOptions object.
   */
  QUILL_NODISCARD PatternFormatterOptions const& get_pattern_formatter_options() const noexcept
  {
    return _pattern_formatter_options;
  }

  /**
   * Returns a const reference to the sinks vector.
   * @warning The returned sinks should be treated as read-only. Do not modify the Sink objects as they are used by the backend thread
   * @return A constant reference to the std::vector<std::shared_ptr<Sink>> object
   */
  QUILL_NODISCARD std::vector<std::shared_ptr<Sink>> const& get_sinks() const noexcept
  {
    return _sinks;
  }

  /**
   * @brief Checks if the logger is valid.
   * @return True if the logger is valid, false otherwise.
   */
  QUILL_NODISCARD bool is_valid_logger() const noexcept
  {
    return _valid.load(std::memory_order_acquire);
  }

  /**
   * @return The log level of the logger
   */
  QUILL_NODISCARD LogLevel get_log_level() const noexcept
  {
    auto const* self = this;

#if defined(__GNUC__) && !defined(__clang__)
    // GCC warns about potential null pointer access when logger might be
    // uninitialized during LTO analysis
    asm volatile("" : "+r"(self));
#endif

    return self->_log_level.load(std::memory_order_relaxed);
  }

  /**
   * Set the log level of the logger. With FrontendOptions::check_runtime_log_level enabled, None
   * mutes both text and binary writes. get_log_level() reports the configured level in either mode.
   * @param new_log_level The new log level
   */
  void set_log_level(LogLevel new_log_level)
  {
    if (QUILL_UNLIKELY(new_log_level == LogLevel::Backtrace))
    {
      QUILL_THROW(QuillError{"LogLevel::Backtrace is only used internally. Please don't use it."});
    }

    _log_level.store(new_log_level, std::memory_order_relaxed);
  }

  /**
   * Sets the flush interval for logging based on message count.
   *
   * When enabled, this will automatically call flush_log after the specified
   * number of messages have been logged
   *
   * This is particularly valuable when:
   * - Running the application in a debugger, pass flush_every_n_messages == 1
   * - Requiring synchronized logging for debugging, pass flush_every_n_messages == 1
   * - Dropping messages in a high-throughput simulation when using BoundedQueue, that you normally wouldn't drop in production environment
   *
   * @warning Enabling immediate flush can significantly impact application performance
   * and should only be used during debugging. It is disabled by default.
   * @note With BackendOptions::synchronous every message is flushed, whatever this interval is.
   * @note This function and BackendOptions::synchronous have no effect on a logger whose
   *       FrontendOptions set enable_immediate_flush to false.
   *
   * @param flush_every_n_messages number of messages before auto-flush (0 to disable)
   */
  void set_immediate_flush(uint32_t flush_every_n_messages = 1)
  {
    uint64_t policy = _flush_policy.load(std::memory_order_relaxed);
    while (!_flush_policy.compare_exchange_weak(policy, (policy & synchronous_flush) | flush_every_n_messages,
                                                std::memory_order_relaxed, std::memory_order_relaxed))
    {
    }
  }

  /**
   * Checks if the given log_statement_level can be logged by this logger
   * @return bool if a statement can be logged based on the current log level. Never for
   * LogLevel::None
   */
  template <LogLevel log_statement_level>
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool should_log_statement() const noexcept
  {
    if constexpr (log_statement_level >= LogLevel::None)
    {
      return false;
    }
    else
    {
      return log_statement_level >= get_log_level();
    }
  }

  /**
   * Checks if the given log_statement_level can be logged by this logger
   * @param log_statement_level The log level of the log statement to be logged
   * @return bool if a statement can be logged based on the current log level. Never for
   * LogLevel::None
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool should_log_statement(LogLevel log_statement_level) const noexcept
  {
    return (log_statement_level < LogLevel::None) && (log_statement_level >= get_log_level());
  }

  /***/
  QUILL_NODISCARD static bool is_current_thread_backend_thread() noexcept
  {
    return _backend_thread_flag();
  }

  /**
   * True from the end of the backend worker's initialization until its final drain has finished.
   * flush_log() and remove_logger_blocking() do not queue a request while it is false.
   */
  QUILL_NODISCARD static bool is_backend_running() noexcept
  {
    return _backend_running_flag().load(std::memory_order_acquire);
  }

  /**
   * With BackendOptions::synchronous, writes the queued records of every thread and flushes the
   * sinks on the calling thread. Does nothing in a sink or a formatter, which already run there.
   * @param is_retry true for a call that still waits for space in its queue: only writes the
   * records of this thread. A sink that logs about each flush, or about each record of a busy
   * thread, would fill the queue again each time
   * @return false when the backend has a thread, or does not run
   */
  static bool run_synchronous_backend(bool is_retry = false)
  {
    auto* const run_backend = synchronous_backend().load(std::memory_order_acquire);

    if (run_backend)
    {
      run_backend(is_retry);
    }

    return run_backend != nullptr;
  }

  /** For a loop that waits for the backend: waits for its thread or does its work */
  static void wait_for_backend(uint32_t& attempt, uint64_t sleep_duration_ns)
  {
    if (!run_synchronous_backend())
    {
      backoff_wait(attempt, sleep_duration_ns);
    }
  }

  /** As wait_for_backend(), for a loop that waits until a request fits in a full dropping queue */
  static void wait_for_queue_space(uint32_t& attempt, uint64_t sleep_duration_ns)
  {
    if (run_synchronous_backend(attempt != 0))
    {
      ++attempt;
    }
    else
    {
      backoff_wait(attempt, sleep_duration_ns);
    }
  }

protected:
  friend class BackendWorker;
  friend class LoggerManager;

  /** The bit of _flush_policy that is set with BackendOptions::synchronous */
  static constexpr uint64_t synchronous_flush{uint64_t{1} << 32u};

  /** Called by LoggerManager when BackendOptions::synchronous starts or ends */
  void set_synchronous(bool value) noexcept
  {
    if (value)
    {
      _flush_policy.fetch_or(synchronous_flush, std::memory_order_relaxed);
    }
    else
    {
      _flush_policy.fetch_and(~synchronous_flush, std::memory_order_relaxed);
    }
  }

  /** Marks the logger as removed. Called by LoggerManager when the logger is removed */
  void mark_invalid() noexcept { _valid.store(false, std::memory_order_release); }

  /***/
  static void set_current_thread_is_backend_thread(bool value) noexcept
  {
    _backend_thread_flag() = value;
  }

  // The two flags are defined once, in the setup headers: see quill/core/ThreadContextManager.h
  static bool& _backend_thread_flag() noexcept { return backend_thread_flag(); }

  /***/
  static void set_backend_running(bool value) noexcept
  {
    _backend_running_flag().store(value, std::memory_order_release);
  }

  /***/
  static std::atomic<bool>& _backend_running_flag() noexcept { return backend_running_flag(); }

  // -- frontend access BEGIN --
  std::string _logger_name; /* Set by the frontend once, accessed by the frontend AND backend */
  UserClockSource* _user_clock{nullptr}; /* Non-owned; used by the frontend, the backend only compares the pointer */
  std::atomic<uint64_t> _flush_policy{0}; /* The messages of set_immediate_flush() and synchronous_flush */
  std::atomic<uint32_t> _messages_since_last_flush{0}; /* used by frontend only */
  ClockSourceType const _clock_source; /* Built-in clock selection or User for a supplied clock object. */
  std::atomic<LogLevel> _log_level{LogLevel::Info}; /* used by frontend only */
  std::atomic<bool> _valid{true}; /* Updated by the frontend at any time, accessed by the backend */
  // -- frontend access END --

  // -- backend access BEGIN --
  LogLevel _backtrace_flush_level{LogLevel::None}; /** Applied with the queued capacity */

  enum class EncodedArgs : uint8_t
  {
    Unknown,
    Unused,
    Used
  };
  EncodedArgs _encoded_args{EncodedArgs::Unknown}; /* Whether a sink writes LogRecord::encoded_args. The backend thread sets this once */
  TimestampType const _timestamp_type; /* What the timestamps of the records are */
  PatternFormatterOptions _pattern_formatter_options; /* Set by the frontend once and accessed by the backend to initialise PatternFormatter */
  std::vector<std::shared_ptr<Sink>> _sinks; /* Set by the frontend once and accessed by the backend */
  std::shared_ptr<PatternFormatter> _pattern_formatter; /* The backend thread will set this once, we never access it on the frontend */
  std::shared_ptr<BacktraceStorage> _backtrace_storage; /* The backend thread will construct this, we never access it on the frontend */
};
} // namespace detail

QUILL_END_NAMESPACE
