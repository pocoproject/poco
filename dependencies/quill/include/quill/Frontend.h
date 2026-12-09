/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/Logger.h"
#include "quill/UserClockSource.h"
#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/FrontendOptions.h"
#include "quill/core/LoggerManager.h"
#include "quill/core/MetricManager.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/core/QuillError.h"
#include "quill/core/SinkManager.h"
#include "quill/core/ThreadContextManager.h"
#include "quill/sinks/Sink.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <cstddef>
  #include <initializer_list>
  #include <memory>
  #include <string>
  #include <type_traits>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

template <typename TFrontendOptions>
class FrontendImpl
{
public:
  using frontend_options_t = TFrontendOptions;
  using logger_t = LoggerImpl<frontend_options_t>;
  using clock_source_t = typename logger_t::clock_source_t;

  /**
   * @brief Pre-allocates the thread-local data needed for the current thread.
   *
   * Although optional, it is recommended to invoke this function during the thread initialization
   * phase before the first log message.
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   */
  QUILL_ATTRIBUTE_COLD static void preallocate()
  {
    // Creating the thread context allocates its queue. Nothing is read from the queue here: when
    // this thread has logged before, the backend may be reading it and freeing its older nodes.
    (void)detail::get_checked_local_thread_context<TFrontendOptions>();
  }

  /**
   * Shrink the thread-local SPSC queue to the specified target capacity.
   *
   * This function helps manage memory usage by reducing the size of the thread-local queue.
   * In scenarios where a thread pool executes multiple jobs, one job might log a burst of messages
   * that causes the queue to grow significantly. Subsequent jobs may not require such a large capacity,
   * so you can call this function to explicitly shrink the queue to a smaller size.
   *
   * @note This function only applies when using the **UnboundedQueue** configuration. It will have no effect
   *       if the BoundedQueue is enabled.
   * @note The function will only shrink the queue if the provided target capacity is smaller than the current
   *       queue capacity. If the target capacity is greater than or equal to the current capacity, no change is made.
   * @warning The Logger object may maintain multiple thread-local queues. This function will only shrink the queue
   *          associated with the calling thread, so it is important that the appropriate thread invokes it.
   *
   * @param capacity The desired new capacity for the thread-local SPSC queue.
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   */
  static void shrink_thread_local_queue(size_t capacity)
  {
    if constexpr (logger_t::using_unbounded_queue)
    {
      detail::get_checked_local_thread_context<TFrontendOptions>()
        ->template get_spsc_queue<TFrontendOptions::queue_type>()
        .shrink(capacity);
    }
  }

  /**
   * Retrieve the current capacity of the thread-local SPSC queue.
   *
   * This function returns the capacity of the SPSC queue that belongs to the calling thread.
   * It is particularly useful for monitoring how much an UnboundedQueue has grown over time,
   * while for a BoundedQueue, the capacity remains constant.
   *
   * @note When using an UnboundedQueue, the function returns the capacity as determined by the producer,
   *       reflecting the dynamic growth of the queue. For a BoundedQueue, the returned capacity is fixed.
   * @note Since the Logger object can maintain multiple thread-local queues, this function always returns
   *       the capacity of the queue associated with the thread that calls it. Ensure that the correct thread
   *       is invoking this function to check its own queue.
   *
   * @return The current capacity of the thread-local SPSC queue.
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   */
  QUILL_NODISCARD static size_t get_thread_local_queue_capacity()
  {
    if constexpr (logger_t::using_unbounded_queue)
    {
      return detail::get_checked_local_thread_context<TFrontendOptions>()
        ->template get_spsc_queue<TFrontendOptions::queue_type>()
        .producer_capacity();
    }
    else
    {
      return detail::get_checked_local_thread_context<TFrontendOptions>()
        ->template get_spsc_queue<TFrontendOptions::queue_type>()
        .capacity();
    }
  }

  /**
   * @brief Creates a new sink with the specified name.
   *
   * @param sink_name The name of the sink.
   * @param args The arguments to pass to the sink constructor.
   * @return A shared pointer to the created sink.
   * @throws QuillError if a sink with the same name already exists.
   */
  template <typename TSink, typename... Args>
  static std::shared_ptr<TSink> create_sink(std::string const& sink_name, Args&&... args)
  {
    return detail::SinkManager::instance().create_sink<TSink>(sink_name, static_cast<Args&&>(args)...);
  }

  /**
   * @brief Creates a new file sink for the specified path.
   *
   * Use this overload for a path that a std::string sink name cannot spell. On Windows a
   * std::string name is decoded with the active code page, while a path built from a wide
   * string keeps every character.
   *
   * @param file_path The path of the file.
   * @param args The arguments to pass to the sink constructor after the path.
   * @return A shared pointer to the created sink.
   * @throws QuillError if a sink for the same file already exists.
   */
  template <typename TSink, typename TPath, typename... Args, std::enable_if_t<std::is_same_v<TPath, fs::path>, int> = 0>
  static std::shared_ptr<TSink> create_sink(TPath const& file_path, Args&&... args)
  {
    return detail::SinkManager::instance().create_file_sink<TSink>(file_path, static_cast<Args&&>(args)...);
  }

  /**
   * @brief Creates a new sink or retrieves an existing one with the specified name.
   *
   * @param sink_name The name of the sink.
   * @param args The arguments to pass to the sink constructor.
   * @return A shared pointer to the created or retrieved sink.
   * @note If a compatible sink with the specified name already exists, it is returned and the
   *       provided constructor arguments are ignored.
   * @throws QuillError if a sink with the same name exists with an incompatible type and RTTI is
   *         enabled. In QUILL_NO_EXCEPTIONS builds this condition invokes the fatal error path
   *         instead.
   * @warning Without RTTI, Quill cannot diagnose an incompatible existing type. Callers must use
   *          each sink name only with the same type, or with a compatible base type.
   */
  template <typename TSink, typename... Args>
  static std::shared_ptr<TSink> create_or_get_sink(std::string const& sink_name, Args&&... args)
  {
    return detail::SinkManager::instance().create_or_get_sink<TSink>(sink_name, static_cast<Args&&>(args)...);
  }

  /**
   * @brief Creates a new file sink or retrieves the existing one for the specified path.
   *
   * Use this overload for a path that a std::string sink name cannot spell. On Windows a
   * std::string name is decoded with the active code page, while a path built from a wide
   * string keeps every character. A sink created through either overload is found through the
   * other when both name the same file.
   *
   * @param file_path The path of the file.
   * @param args The arguments to pass to the sink constructor after the path.
   * @return A shared pointer to the created or retrieved sink.
   * @note If a compatible sink for the file already exists, it is returned and the provided
   *       constructor arguments are ignored.
   * @throws QuillError if a sink for the same file exists with an incompatible type and RTTI is
   *         enabled.
   */
  template <typename TSink, typename TPath, typename... Args, std::enable_if_t<std::is_same_v<TPath, fs::path>, int> = 0>
  static std::shared_ptr<TSink> create_or_get_sink(TPath const& file_path, Args&&... args)
  {
    return detail::SinkManager::instance().create_or_get_file_sink<TSink>(
      file_path, static_cast<Args&&>(args)...);
  }

  /**
   * @brief Retrieves an existing sink with the specified name.
   *
   * For a file sink whose path goes through a symlink that was later retargeted, this may return
   * a previously registered sink, or no sink, depending on the spelling. Use create_or_get_sink()
   * to get the sink of the file the path resolves to now.
   *
   * @param sink_name The name of the sink.
   * @return std::shared_ptr<Sink> A shared pointer to the retrieved sink.
   * @throws QuillError if the sink does not exist.
   */
  QUILL_NODISCARD static std::shared_ptr<Sink> get_sink(std::string const& sink_name)
  {
    return detail::SinkManager::instance().get_sink(sink_name);
  }

  /**
   * @brief Retrieves the existing file sink of the specified path.
   *
   * Use this overload for a path that a std::string sink name cannot spell, as with
   * create_or_get_sink(). It finds the sink of the file whichever overload created it.
   *
   * @param file_path The path of the file.
   * @return std::shared_ptr<Sink> A shared pointer to the retrieved sink.
   * @throws QuillError if the file has no sink.
   */
  template <typename TPath, std::enable_if_t<std::is_same_v<TPath, fs::path>, int> = 0>
  QUILL_NODISCARD static std::shared_ptr<Sink> get_sink(TPath const& file_path)
  {
    return detail::SinkManager::instance().get_file_sink(file_path);
  }

  /**
   * @brief Registers a new runtime metric and returns owned metadata for it.
   *
   * The MetricManager owns the returned MetricMetadata for the process lifetime, so the returned
   * pointer is stable and can be passed directly to QUILL_METRIC / logger->publish_metric().
   * `metric_key` is Quill's unique registration and lookup key for the metric metadata.
   * `metric_name` must be non-empty but does not need to be unique, so multiple metric keys may
   * reuse the same name when that fits the sink's export model.
   *
   * @throws QuillError if `metric_key` has already been registered.
   */
  QUILL_NODISCARD static MetricMetadata const* create_metric(std::string const& metric_key,
                                                             std::string const& metric_name,
                                                             std::vector<MetricLabel> const& labels = {})
  {
    return detail::MetricManager::instance().create_metric(metric_key, metric_name, labels);
  }

  /**
   * @brief Registers a runtime metric or returns the existing MetricMetadata pointer.
   *
   * `metric_key` is the unique identifier. `metric_name` must be non-empty but is not required to
   * be unique.
   *
   * If a metric with the same `metric_key` already exists, the existing pointer is returned
   * unchanged and `metric_name` and `labels` are ignored. Use create_metric() if you need strict
   * registration by unique key.
   */
  QUILL_NODISCARD static MetricMetadata const* create_or_get_metric(std::string const& metric_key,
                                                                    std::string const& metric_name,
                                                                    std::vector<MetricLabel> const& labels = {})
  {
    return detail::MetricManager::instance().create_or_get_metric(metric_key, metric_name, labels);
  }

  /**
   * Looks up an existing metric.
   * @param metric_key metric key used during creation
   * @return the stored metric
   * @throws QuillError if no metric with the given key has been registered.
   */
  QUILL_NODISCARD static MetricMetadata const* get_metric(std::string const& metric_key)
  {
    return detail::MetricManager::instance().get_metric(metric_key);
  }

  /**
   * @brief Creates a new logger with the specified name.
   *
   * @param logger_name The name of the logger.
   * @param sink A shared pointer to the sink to associate with the logger.
   * @param pattern_formatter_options Contains the formatting configuration for PatternFormatter
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock).
   *              A non-default frontend clock_type requires a matching user-clock reference.
   *
   * @return Logger* A pointer to the created logger.
   * @throws QuillError if a logger with the same name already exists or is pending removal, or if
   * TFrontendOptions differ from the FrontendOptions of existing queues or loggers.
   */
  static logger_t* create_logger(std::string const& logger_name, std::shared_ptr<Sink> sink,
                                 PatternFormatterOptions const& pattern_formatter_options = PatternFormatterOptions{},
                                 clock_source_t clock = ClockSource::tsc())
  {
    std::vector<std::shared_ptr<Sink>> sinks;
    sinks.push_back(static_cast<std::shared_ptr<Sink>&&>(sink));

    return _cast_to_logger(detail::LoggerManager::instance().create_logger<logger_t>(
      logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
      pattern_formatter_options, clock.source_type(), clock.get()));
  }

  /**
   * @brief Creates a new logger with the specified name and multiple sinks.
   *
   * @param logger_name The name of the logger.
   * @param sinks A vector of shared pointers to sinks to associate with the logger.
   * @param pattern_formatter_options Contains the formatting configuration for PatternFormatter
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock).
   *              A non-default frontend clock_type requires a matching user-clock reference.
   * @return Logger* A pointer to the created logger.
   * @throws QuillError if a logger with the same name already exists or is pending removal, or if
   * TFrontendOptions differ from the FrontendOptions of existing queues or loggers.
   */
  static logger_t* create_logger(std::string const& logger_name, std::vector<std::shared_ptr<Sink>> sinks,
                                 PatternFormatterOptions const& pattern_formatter_options = PatternFormatterOptions{},
                                 clock_source_t clock = ClockSource::tsc())
  {
    return _cast_to_logger(detail::LoggerManager::instance().create_logger<logger_t>(
      logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
      pattern_formatter_options, clock.source_type(), clock.get()));
  }

  /**
   * @brief Creates a new logger with the specified name and multiple sinks.
   *
   * @param logger_name The name of the logger.
   * @param sinks An initializer list of shared pointers to sinks to associate with the logger.
   * @param pattern_formatter_options Contains the formatting configuration for PatternFormatter
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock).
   *              A non-default frontend clock_type requires a matching user-clock reference.
   * @return Logger* A pointer to the created logger.
   * @throws QuillError if a logger with the same name already exists or is pending removal, or if
   * TFrontendOptions differ from the FrontendOptions of existing queues or loggers.
   */
  static logger_t* create_logger(std::string const& logger_name,
                                 std::initializer_list<std::shared_ptr<Sink>> sinks,
                                 PatternFormatterOptions const& pattern_formatter_options = PatternFormatterOptions{},
                                 clock_source_t clock = ClockSource::tsc())
  {
    return create_logger(logger_name, std::vector<std::shared_ptr<Sink>>{sinks}, pattern_formatter_options, clock);
  }

  /**
   * @brief Creates a new logger or retrieves an existing one with the specified name.
   *
   * @param logger_name The name of the logger.
   * @param sink A shared pointer to the sink to associate with the logger.
   * @param pattern_formatter_options Contains the formatting configuration for PatternFormatter
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock).
   *              A non-default frontend clock_type requires a matching user-clock reference.
   *
   * @note If a logger with the specified name already exists, the existing logger is returned
   *       and the provided sinks, pattern, and clock configuration are ignored.
   * @note Recreating a logger with the same name while a previous logger is still pending
   *       asynchronous removal will throw `QuillError`. Use remove_logger_blocking() while the
   *       backend runs when you need synchronous removal before recreating a logger.
   *
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   * @return Logger* A pointer to the created or retrieved logger.
   */
  static logger_t* create_or_get_logger(std::string const& logger_name, std::shared_ptr<Sink> sink,
                                        PatternFormatterOptions const& pattern_formatter_options = PatternFormatterOptions{},
                                        clock_source_t clock = ClockSource::tsc())
  {
    std::vector<std::shared_ptr<Sink>> sinks;
    sinks.push_back(static_cast<std::shared_ptr<Sink>&&>(sink));

    return _cast_to_logger(detail::LoggerManager::instance().create_or_get_logger<logger_t>(
      logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
      pattern_formatter_options, clock.source_type(), clock.get()));
  }

  /**
   * @brief Creates a new logger or retrieves an existing one with the specified name and multiple sinks.
   *
   * @param logger_name The name of the logger.
   * @param sinks A vector of shared pointers to sinks to associate with the logger.
   * @param pattern_formatter_options Contains the formatting configuration for PatternFormatter
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock).
   *              A non-default frontend clock_type requires a matching user-clock reference.
   * @note If a logger with the specified name already exists, the existing logger is returned
   *       and the provided sinks, pattern, and clock configuration are ignored.
   * @note Recreating a logger with the same name while a previous logger is still pending
   *       asynchronous removal will throw `QuillError`. Use remove_logger_blocking() while the
   *       backend runs when you need synchronous removal before recreating a logger.
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   * @return Logger* A pointer to the created or retrieved logger.
   */
  static logger_t* create_or_get_logger(std::string const& logger_name, std::vector<std::shared_ptr<Sink>> sinks,
                                        PatternFormatterOptions const& pattern_formatter_options = PatternFormatterOptions{},
                                        clock_source_t clock = ClockSource::tsc())
  {
    return _cast_to_logger(detail::LoggerManager::instance().create_or_get_logger<logger_t>(
      logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
      pattern_formatter_options, clock.source_type(), clock.get()));
  }

  /**
   * @brief Creates a new logger or retrieves an existing one with the specified name and multiple sinks.
   *
   * @param logger_name The name of the logger.
   * @param sinks An initializer list of shared pointers to sinks to associate with the logger.
   * @param pattern_formatter_options Contains the formatting configuration for PatternFormatter
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock).
   *              A non-default frontend clock_type requires a matching user-clock reference.
   * @note If a logger with the specified name already exists, the existing logger is returned
   *       and the provided sinks, pattern, and clock configuration are ignored.
   * @note Recreating a logger with the same name while a previous logger is still pending
   *       asynchronous removal will throw `QuillError`. Use remove_logger_blocking() while the
   *       backend runs when you need synchronous removal before recreating a logger.
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   * @return Logger* A pointer to the created or retrieved logger.
   */
  static logger_t* create_or_get_logger(std::string const& logger_name,
                                        std::initializer_list<std::shared_ptr<Sink>> sinks,
                                        PatternFormatterOptions const& pattern_formatter_options = PatternFormatterOptions{},
                                        clock_source_t clock = ClockSource::tsc())
  {
    return create_or_get_logger(logger_name, std::vector<std::shared_ptr<Sink>>{sinks},
                                pattern_formatter_options, clock);
  }

  /**
   * @brief Creates a new logger or retrieves an existing one that shares the same options as the specified logger.
   *
   * This function allows you to create or obtain a logger identified by `logger_name`. If a logger with the
   * same name already exists, its configuration options will be used. If it does not exist, a new logger
   * will be created with the same options as the provided `source_logger`.
   *
   * @param logger_name The name of the logger to create or retrieve.
   * @param source_logger The logger from which to copy the configuration options.
   * @note The source must use the same FrontendOptions. Its clock object is shared, not copied.
   * @note Recreating a logger with the same name while a previous logger is still pending
   *       asynchronous removal will throw `QuillError`. Use remove_logger_blocking() while the
   *       backend runs when you need synchronous removal before recreating a logger.
   * @throws QuillError if TFrontendOptions differ from the FrontendOptions of existing queues or
   * loggers
   * @return A pointer to the logger instance, either newly created or retrieved.
   */
  static logger_t* create_or_get_logger(std::string const& logger_name, detail::LoggerBase* source_logger = nullptr)
  {
    detail::LoggerBase* logger_base = detail::LoggerManager::instance().create_or_get_logger<logger_t>(
      logger_name, source_logger ? _cast_to_logger(source_logger) : nullptr);

    if (QUILL_UNLIKELY(!logger_base))
    {
      QUILL_THROW(QuillError{
        "create_or_get_logger(logger_name, source_logger) requires a valid source_logger when "
        "the logger does not already exist"});
    }

    return _cast_to_logger(logger_base);
  }

  /**
   * @brief Asynchronously removes the specified logger.
   *
   * When a logger is removed, if its underlying sinks are not shared by any other logger,
   * they are destructed, and any associated files are also closed.
   *
   * A common use case for this function is when you want to close the underlying files that the logger is using.
   *
   * Since the exact removal timing is unknown, you should not attempt to create a new logger
   * with the same name as the one being removed.
   *
   * @note This function is thread-safe. However, removing the same logger (`logger_t*`) from multiple threads is not allowed. You must ensure that remove_logger is only called by a single thread for a given logger.
   * @warning After calling this function, no thread should use this logger.
   *
   * @param logger A pointer to the logger to remove.
   */
  static void remove_logger(detail::LoggerBase* logger)
  {
    if (!logger)
    {
      return;
    }

    detail::LoggerManager::instance().remove_logger(logger);
  }

  /**
   * @brief Asynchronously removes the specified logger and blocks until removal is complete.
   *
   * When a logger is removed, any files associated with its sinks are also closed.
   *
   * A use case for this function is when you want to change the sinks of a logger.
   * You can call this function to remove the logger and then recreate it with new sinks and the same name.
   * However, no other threads should be using the logger after the call to this function.
   *
   * @note This function is thread-safe. However, removing the same logger (`logger_t*`) from multiple threads is not allowed. You must ensure that remove_logger_blocking is only called by a single thread for a given logger.
   * @note When no backend worker is running, before Backend::start(...), after Backend::stop(), or
   * in a DLL or shared library with its own copy of Quill (see QUILL_DLL_EXPORT), the logger is
   * marked for removal and the function returns without waiting. A backend started later removes
   * it; until then, creating a logger with its name throws. A call that has queued its request, or
   * waits for space in a full blocking queue, when the backend stops keeps waiting for a backend.
   * @note This function must not be called from backend-thread callbacks because it waits for the backend worker.
   * @note The logger is removed eventually, also while other threads keep logging through other
   * loggers, as long as the timestamps of their records advance: the backend removes it when it
   * has processed the records that were queued or cached by the time it noticed the removal.
   * Records that were logged after the call can be among them, and are then written first.
   * @warning After calling this function, no thread should use this logger.
   *
   * @param logger A pointer to the logger to remove.
   * @param sleep_duration_ns The requested sleep in nanoseconds between retries after the initial
   * yields. On Windows the sleep duration is rounded up to whole milliseconds. 0 always yields.
   */
  static void remove_logger_blocking(logger_t* logger, uint32_t sleep_duration_ns = 100)
  {
    if (!logger)
    {
      return;
    }

    if (QUILL_UNLIKELY(detail::LoggerBase::is_current_thread_backend_thread()))
    {
      QUILL_THROW(QuillError{
        "Frontend::remove_logger_blocking() cannot be called from the backend worker thread"});
    }

    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::LoggerRemovalRequest};

    std::atomic<bool> logger_removal_complete{false};
    std::atomic<bool>* logger_removal_complete_ptr = &logger_removal_complete;

    if (QUILL_UNLIKELY(!detail::LoggerBase::is_backend_running()))
    {
      // No backend would process the request: mark the logger as remove_logger() does, and a
      // backend started later removes it
      detail::LoggerManager::instance().remove_logger(logger);
      return;
    }

    // We do not want to drop the message if a dropping queue is used
    uint32_t attempt{0};
    while (!logger->log_statement(&macro_metadata, reinterpret_cast<uintptr_t>(logger_removal_complete_ptr),
                                  logger->get_logger_name()))
    {
      if constexpr (logger_t::using_unbounded_queue)
      {
        if (detail::get_local_thread_context<TFrontendOptions>()->last_event_larger_than_queue())
        {
          QUILL_THROW(QuillError{"Could not grow the queue to enqueue the logger removal request"});
        }
      }

      if (QUILL_UNLIKELY(!detail::LoggerBase::is_backend_running()))
      {
        // A full dropping queue that no backend would drain: only mark the logger. A blocking
        // queue waits for space in log_statement() instead, as for any log record
        detail::LoggerManager::instance().remove_logger(logger);
        return;
      }

      detail::backoff_wait(attempt, sleep_duration_ns);
    }

    detail::LoggerManager::instance().remove_logger(logger);

    // The caller thread keeps checking the flag until the logger is removed. The queued request
    // holds the address of logger_removal_complete, so this waits even if the backend stops
    // meanwhile: a backend started later processes the request.
    attempt = 0;
    while (!logger_removal_complete.load())
    {
      detail::backoff_wait(attempt, sleep_duration_ns);
    }
  }

  /**
   * @brief Retrieves an existing logger with the specified name.
   *
   * @param logger_name The name of the logger.
   * @return Logger* A pointer to the retrieved logger, or nullptr if not found.
   *
   * @note Returns nullptr on miss on purpose so callers can check for a removed logger
   *       without catching an exception (e.g., after the async remove_logger() path).
   *       get_sink() and get_metric() are stricter and throw — they have no comparable
   *       use case for an expected miss.
   */
  QUILL_NODISCARD static logger_t* get_logger(std::string const& logger_name)
  {
    detail::LoggerBase* logger = detail::LoggerManager::instance().get_logger(logger_name);
    return logger ? _cast_to_logger(logger) : nullptr;
  }

  /**
   * @brief Retrieves all registered valid loggers.
   * @note If `remove_logger()` is called from this or another thread, the return value
   *       of this function will become invalid.
   * @return A vector containing all registered loggers.
   */
  QUILL_NODISCARD static std::vector<logger_t*> get_all_loggers()
  {
    std::vector<detail::LoggerBase*> logger_bases = detail::LoggerManager::instance().get_all_loggers();

    std::vector<logger_t*> loggers;

    for (auto const& logger_base : logger_bases)
    {
      loggers.push_back(_cast_to_logger(logger_base));
    }

    return loggers;
  }

  /**
   * Returns the first valid logger that is found. This is useful when you do not want to use the
   * std::vector<logger_t*> return value of get_all_loggers.
   *
   * @return A pointer to the first valid logger, or nullptr if no valid logger is found.
   * @throws QuillError if the logger was created with other FrontendOptions
   */
  QUILL_NODISCARD static logger_t* get_valid_logger()
  {
    detail::LoggerBase* logger = detail::LoggerManager::instance().get_valid_logger();
    return logger ? _cast_to_logger(logger) : nullptr;
  }

  /**
   * @brief Counts the number of existing loggers, including any invalidated loggers.
   * This function can be useful for verifying if a logger has been removed after calling
   * remove_logger() by the backend, as removal occurs asynchronously.
   * @return The number of loggers.
   */
  QUILL_NODISCARD static size_t get_number_of_loggers() noexcept
  {
    return detail::LoggerManager::instance().get_number_of_loggers();
  }

private:
  QUILL_NODISCARD static logger_t* _cast_to_logger(detail::LoggerBase* logger_base)
  {
    QUILL_ASSERT(logger_base, "logger_base is nullptr in Frontend::_cast_to_logger()");

#if QUILL_USE_RTTI
    // MSVC may warn that a variable with the same name is hidden by this declaration,
    // so the variable is prefixed with an underscore ('_') to avoid shadowing.
    auto* _logger_cast = dynamic_cast<logger_t*>(logger_base);

    if (QUILL_UNLIKELY(!_logger_cast))
    {
      QUILL_THROW(QuillError{"Failed to cast logger. Invalid logger type."});
    }
#else
    // MSVC may warn that a variable with the same name is hidden by this declaration,
    // so the variable is prefixed with an underscore ('_') to avoid shadowing.
    auto* _logger_cast = static_cast<logger_t*>(logger_base);
#endif

    return _logger_cast;
  }
};

using Frontend = FrontendImpl<FrontendOptions>;

QUILL_END_EXPORT

QUILL_END_NAMESPACE
