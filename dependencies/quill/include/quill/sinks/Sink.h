/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"                  // IWYU pragma: export
#include "quill/core/LogLevel.h"                // IWYU pragma: export
#include "quill/core/PatternFormatterOptions.h" // IWYU pragma: export
#include "quill/core/QuillError.h"              // IWYU pragma: export
#include "quill/core/Spinlock.h"
#include "quill/filters/Filter.h"     // IWYU pragma: export
#include "quill/sinks/BinaryRecord.h" // IWYU pragma: export
#include "quill/sinks/LogRecord.h"    // IWYU pragma: export
#include "quill/sinks/MetricRecord.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <atomic>
  #include <memory>
  #include <optional>
  #include <string>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
class ArgsEncoder;
class BackendWorker;
} // namespace detail

/** Forward Declarations **/
QUILL_BEGIN_EXPORT

class PatternFormatter;

QUILL_END_EXPORT

QUILL_BEGIN_EXPORT
/**
 * Base class for sinks
 */
class Sink
{
public:
  /**
   * Constructor
   * Uses the default pattern formatter
   */
  // {} rather than std::nullopt, on which nvcc 12.0 crashes in C++20
  explicit Sink(std::optional<PatternFormatterOptions> override_pattern_formatter_options = {})
    : _override_pattern_formatter_options(std::move(override_pattern_formatter_options))
  {
  }

  /**
   * Destructor
   */
  virtual ~Sink() = default;

  Sink(Sink const&) = delete;
  Sink& operator=(Sink const&) = delete;

  /**
   * @brief Sets a log level filter on the sink.
   * @note Thread safe.
   * @param log_level The log level severity.
   */
  void set_log_level_filter(LogLevel log_level)
  {
    _log_level.store(log_level, std::memory_order_relaxed);
  }

  /**
   * @brief Returns the current log level filter set on the sink.
   * @note Thread safe.
   * @return The current log level filter.
   */
  QUILL_NODISCARD LogLevel get_log_level_filter() const noexcept
  {
    return _log_level.load(std::memory_order_relaxed);
  }

  /**
   * @brief Flushes the sink right after each record at or above this level, e.g. LogLevel::Error so
   * that an error does not wait in the buffer of a file. LogLevel::None, the default, turns it off.
   * @note Thread safe. The backend flushes: the thread that logs does not wait.
   * @param log_level The lowest log level that flushes the sink.
   */
  void set_flush_level(LogLevel log_level)
  {
    _flush_level.store(log_level, std::memory_order_relaxed);
  }

  /**
   * @brief Adds a new filter to the sink.
   * @note Thread safe.
   * @param filter Unique pointer to the filter instance.
   */
  void add_filter(std::unique_ptr<Filter> filter)
  {
    if (QUILL_UNLIKELY(!filter))
    {
      QUILL_THROW(QuillError{"Filter pointer is nullptr"});
    }

    // Call the user-overridable name accessor before taking the lock.
    std::string filter_name = filter->get_filter_name();

    bool duplicate_name{false};

    QUILL_TRY
    {
      // Lock and add this filter to our global collection
      detail::LockGuard const lock{_global_filters_lock};

      // Check if the same filter already exists
      auto const search_filter_it = std::find_if(_global_filters.cbegin(), _global_filters.cend(),
                                                 [&filter_name](RegisteredFilter const& elem_filter)
                                                 { return elem_filter.filter_name == filter_name; });

      duplicate_name = (search_filter_it != _global_filters.cend());

      if (!duplicate_name)
      {
        _global_filters.emplace_back(std::move(filter_name), std::move(filter));

        // Indicate a new filter was added - here relaxed is okay as the spinlock will do acq-rel on destruction
        _new_filter.store(true, std::memory_order_relaxed);
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Release the lock before an uncaught rethrow can invoke terminate().
      throw;
    }
#endif

    // Throw after releasing the lock: an uncaught exception terminates without unwinding, and
    // the backend takes this lock to pick up new filters.
    if (QUILL_UNLIKELY(duplicate_name))
    {
      QUILL_THROW(QuillError{"Filter with the same name already exists"});
    }
  }

  /**
   * @brief Writes a formatted log record. Called on the backend thread.
   * @param record the record; its views are valid only during this call
   */
  QUILL_ATTRIBUTE_HOT virtual void write_log(LogRecord const& record) = 0;

  /**
   * @brief Publishes a metric sample. Called on the backend thread.
   *
   * The default implementation ignores metric events so log-only sinks do not need to
   * implement metrics support.
   */
  QUILL_ATTRIBUTE_HOT virtual void write_metric(MetricRecord const& /* record */) {}

  /**
   * @brief Writes the bytes of a binary record, logged with LOG_BINARY. Called on the backend thread.
   *
   * The sink log level and filters do not apply to binary records. The default implementation
   * ignores them, so sinks that only write text do not need to implement binary support.
   */
  QUILL_ATTRIBUTE_HOT virtual void write_binary(BinaryRecord const& /* record */) {}

  /**
   * @brief Flushes the sink, synchronizing it with its output. Called on the backend thread.
   * @param flush_reason why the backend requested the flush
   * @note Shutdown may request another Final flush after draining diagnostics generated by the
   *       first flush. Sinks must remain writable between these requests.
   */
  QUILL_ATTRIBUTE_HOT virtual void flush_sink(SinkFlushReason flush_reason) = 0;

  /**
   * @brief Executes periodic tasks by the backend thread, providing an opportunity for the user
   * to perform custom tasks. For example, batch committing to a database, or any other
   * desired periodic operations.
   * @note It is recommended to avoid heavy operations within this function as it may affect performance of the backend thread.
   * @note In exception-enabled builds, exceptions are forwarded to the configured backend error notifier.
   */
  QUILL_ATTRIBUTE_HOT virtual void run_periodic_tasks() {}

protected:
  /**
   * For the constructor of a sink that writes LogRecord::encoded_args. The backend then builds the
   * message of a record only for the filters of the sink and for the other sinks of the logger
   */
  void _set_args_encoder(detail::ArgsEncoder* args_encoder) noexcept
  {
    _args_encoder = args_encoder;
  }

private:
  friend class detail::BackendWorker;

  /** @return true if the sink has filters, which read the message of a record */
  QUILL_NODISCARD bool _has_user_filters() const noexcept
  {
    return !_local_filters.empty() || _new_filter.load(std::memory_order_relaxed);
  }

  /** Applies user-defined filters after the sink log-level check has passed. */
  QUILL_NODISCARD bool _apply_all_user_filters(LogRecord const& record)
  {
    // Update our local collection of the filters
    if (QUILL_UNLIKELY(_new_filter.load(std::memory_order_relaxed)))
    {
      detail::LockGuard const lock{_global_filters_lock};

      // Reserve first and clear the flag last, so an allocation failure keeps the existing
      // filters and leaves the refresh pending. add_filter() sets the flag under this lock.
      _local_filters.reserve(_global_filters.size());
      _local_filters.clear();

      for (auto const& filter : _global_filters)
      {
        _local_filters.push_back(filter.filter.get());
      }

      _new_filter.store(false, std::memory_order_relaxed);
    }

    for (Filter* filter : _local_filters)
    {
      if (!filter->filter(record))
      {
        return false;
      }
    }

    return true;
  }

private:
  struct RegisteredFilter
  {
    RegisteredFilter(std::string filter_name_arg, std::unique_ptr<Filter> filter_arg)
      : filter_name(std::move(filter_name_arg)), filter(std::move(filter_arg))
    {
    }

    std::string filter_name;
    std::unique_ptr<Filter> filter;
  };

  /** Override PatternFormatter for this sink **/
  std::optional<PatternFormatterOptions> _override_pattern_formatter_options; /* Set by the frontend and accessed by the backend to initialise PatternFormatter */
  std::shared_ptr<PatternFormatter> _override_pattern_formatter; /* The backend thread will set this once */

  detail::ArgsEncoder* _args_encoder{nullptr}; /** Owned by the derived sink, see _set_args_encoder() */

  /** Local Filters for this sink **/
  std::vector<Filter*> _local_filters;

  /** Global filter for this sink **/
  std::vector<RegisteredFilter> _global_filters;
  detail::Spinlock _global_filters_lock;

  /** Indicator that a new filter was added **/
  std::atomic<bool> _new_filter{false};

  std::atomic<LogLevel> _log_level{LogLevel::TraceL3};
  std::atomic<LogLevel> _flush_level{LogLevel::None};
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
