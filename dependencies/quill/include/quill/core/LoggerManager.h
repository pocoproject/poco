/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h"
#include "quill/core/LoggerBase.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/core/QuillError.h"
#include "quill/core/Spinlock.h"
#include "quill/core/ThreadContextManager.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <atomic>
  #include <cerrno>
  #include <cstdint>
  #include <cstdlib>
  #include <memory>
  #include <optional>
  #include <string>
  #include <string_view>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

/** Forward Declarations **/
QUILL_BEGIN_EXPORT

class Sink;
class UserClockSource;

QUILL_END_EXPORT

namespace detail
{
class LoggerManager
{
public:
  LoggerManager(LoggerManager const&) = delete;
  LoggerManager& operator=(LoggerManager const&) = delete;

  /***/
  // Named modules do not give in-class definitions implicit inline linkage.
  QUILL_EXPORT static inline LoggerManager& instance() noexcept
  {
    static LoggerManager instance;
    return instance;
  }

  /***/
  QUILL_NODISCARD LoggerBase* get_logger(std::string const& logger_name) const
  {
    LockGuard const lock{_spinlock};
    LoggerBase* logger_base = _find_logger(logger_name);
    return logger_base && logger_base->is_valid_logger() ? logger_base : nullptr;
  }

  /**
   * @return the valid loggers that `accept` returns true for. `accept` runs under the lock, while
   * the backend cannot destroy the logger
   */
  template <typename TAccept>
  QUILL_NODISCARD std::vector<LoggerBase*> get_all_loggers_if(TAccept accept) const
  {
    QUILL_TRY
    {
      LockGuard const lock{_spinlock};

      std::vector<LoggerBase*> loggers;

      for (auto const& elem : _loggers)
      {
        // we can not add invalidated loggers as they can be removed at any time
        if (elem->is_valid_logger() && accept(elem.get()))
        {
          loggers.push_back(elem.get());
        }
      }

      return loggers;
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Release the lock before an uncaught rethrow can invoke terminate().
      throw;
    }
#endif
  }

  /***/
  QUILL_NODISCARD std::vector<LoggerBase*> get_all_loggers() const
  {
    return get_all_loggers_if([](LoggerBase const*) { return true; });
  }

  /**
   * @return the first valid logger that takes log statements and that `accept` returns true for,
   * never the logger of a writer, see _is_writer_logger(). nullptr if there is none
   */
  template <typename TAccept>
  QUILL_NODISCARD LoggerBase* get_valid_logger_if(TAccept accept) const
  {
    LockGuard const lock{_spinlock};

    for (auto const& elem : _loggers)
    {
      if (elem->is_valid_logger() && !_is_writer_logger(*elem) && accept(elem.get()))
      {
        return elem.get();
      }
    }

    return nullptr;
  }

  /** @return get_valid_logger_if() for a logger whose name does not contain `exclude_logger_substr` */
  QUILL_NODISCARD LoggerBase* get_valid_logger(std::string_view exclude_logger_substr = {}) const
  {
    return get_valid_logger_if(
      [exclude_logger_substr](LoggerBase const* logger_base)
      {
        return exclude_logger_substr.empty() ||
          (logger_base->get_logger_name().find(exclude_logger_substr) == std::string::npos);
      });
  }

  /** @return get_valid_logger_if() for a logger whose name contains none of `exclude_logger_substrs` */
  QUILL_NODISCARD LoggerBase* get_valid_logger(std::vector<std::string> const& exclude_logger_substrs) const
  {
    return get_valid_logger_if(
      [&exclude_logger_substrs](LoggerBase const* logger_base)
      {
        for (auto const& exclude_substr : exclude_logger_substrs)
        {
          if (!exclude_substr.empty() &&
              (logger_base->get_logger_name().find(exclude_substr) != std::string::npos))
          {
            return false;
          }
        }

        return true;
      });
  }

  /** Sets the level of every logger that takes log statements, and of those created later */
  QUILL_ATTRIBUTE_COLD void set_log_level(LogLevel log_level)
  {
    if (log_level == LogLevel::Backtrace)
    {
      // Before the lock is taken: if nobody catches this error, the crash handler needs the lock
      QUILL_THROW(QuillError{"LogLevel::Backtrace is only used internally. Please don't use it."});
    }

    LockGuard const lock{_spinlock};

    for (auto const& elem : _loggers)
    {
      if (!_is_writer_logger(*elem))
      {
        elem->set_log_level(log_level);
      }
    }

    // In place of the levels of QUILL_LOG_LEVEL
    _env_log_level = log_level;
    _has_env_log_level = true;
    _env_logger_levels.clear();
    _env_log_level_parsed = true;
  }

  /***/
  QUILL_NODISCARD size_t get_number_of_loggers() const noexcept
  {
    LockGuard const lock{_spinlock};
    return _loggers.size();
  }

  /** For the backend only. Calls cb for every logger, invalidated ones included */
  template <typename TCallback>
  void for_each_logger(TCallback cb) const
  {
    LockGuard const lock{_spinlock};

    for (auto const& elem : _loggers)
    {
      if (cb(elem.get()))
      {
        // When the callback returns true stop the loop early
        break;
      }
    }
  }

  /** Sets BackendOptions::synchronous on every logger, also on the ones that are created later */
  void set_synchronous(bool value) noexcept
  {
    LockGuard const lock{_spinlock};
    _synchronous = value;

    for (auto const& elem : _loggers)
    {
      elem->set_synchronous(value);
    }
  }

  /**
   * @brief Creates a new logger with the given name.
   * @throws QuillError if a logger with the same name already exists.
   */
  template <typename TLogger>
  QUILL_ATTRIBUTE_COLD LoggerBase* create_logger(std::string const& logger_name,
                                                 std::vector<std::shared_ptr<Sink>> sinks,
                                                 PatternFormatterOptions const& pattern_formatter_options,
                                                 ClockSourceType clock_source,
                                                 typename TLogger::clock_object_t* clock,
                                                 std::optional<LogLevel> initial_log_level = std::nullopt)
  {
    QUILL_TRY
    {
      LockGuard const lock{_spinlock};
      _ensure_env_log_level_parsed();

      LoggerBase* existing_logger = _find_logger(logger_name);

      if (existing_logger && !existing_logger->is_valid_logger())
      {
        QUILL_THROW(QuillError{"Logger with name \"" + logger_name +
                               "\" is pending removal and cannot be recreated until the backend "
                               "completes logger cleanup. Use remove_logger_blocking() while the "
                               "backend is running if you need to recreate the logger "
                               "synchronously."});
      }

      if (existing_logger)
      {
        QUILL_THROW(
          QuillError{"Logger with name \"" + logger_name +
                     "\" already exists. "
                     "Use create_or_get_logger() if you want to retrieve the existing logger, "
                     "or choose a different name."});
      }

      return _insert_new_logger<TLogger>(
        logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
        pattern_formatter_options, clock_source, clock, initial_log_level);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Release the lock before an uncaught rethrow can invoke terminate().
      throw;
    }
#endif
  }

  /**
   * @brief Creates a new logger or returns an existing one with the given name.
   * @note If a logger with the specified name already exists, the existing logger is returned
   * and the provided sinks, pattern, clock source, and user clock parameters are ignored.
   */
  template <typename TLogger>
  QUILL_ATTRIBUTE_COLD LoggerBase* create_or_get_logger(std::string const& logger_name,
                                                        std::vector<std::shared_ptr<Sink>> sinks,
                                                        PatternFormatterOptions const& pattern_formatter_options,
                                                        ClockSourceType clock_source,
                                                        typename TLogger::clock_object_t* clock)
  {
    QUILL_TRY
    {
      LockGuard const lock{_spinlock};
      _ensure_env_log_level_parsed();

      LoggerBase* existing_logger = _find_logger(logger_name);

      if (existing_logger && !existing_logger->is_valid_logger())
      {
        QUILL_THROW(QuillError{"Logger with name \"" + logger_name +
                               "\" is pending removal and cannot be recreated until the backend "
                               "completes logger cleanup. Use remove_logger_blocking() while the "
                               "backend is running if you need to recreate the logger "
                               "synchronously."});
      }

      if (existing_logger)
      {
        return existing_logger;
      }

      return _insert_new_logger<TLogger>(logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
                                         pattern_formatter_options, clock_source, clock);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Release the lock before an uncaught rethrow can invoke terminate().
      throw;
    }
#endif
  }

  /***/
  template <typename TLogger>
  LoggerBase* create_or_get_logger(std::string const& logger_name, LoggerBase* source_logger)
  {
    if (!source_logger)
    {
      return get_logger(logger_name);
    }

    // Frontend validates that the source logger uses the same frontend specialization.
    auto* clock = static_cast<typename TLogger::clock_object_t*>(source_logger->_user_clock);
    return create_or_get_logger<TLogger>(logger_name, source_logger->_sinks, source_logger->_pattern_formatter_options,
                                         source_logger->_clock_source, clock);
  }

  /***/
  void remove_logger(LoggerBase* logger_base)
  {
    logger_base->mark_invalid();

    // Every write of true is an exchange. After a store, the backend would synchronize only with
    // that write, and could miss a logger that another thread removed just before it
    _has_invalidated_loggers.exchange(true, std::memory_order_release);
    _loggers_generation.fetch_add(1, std::memory_order_release);
  }

  /***/
  template <typename TCanRemoveLogger>
  QUILL_ATTRIBUTE_COLD std::vector<std::unique_ptr<LoggerBase>> cleanup_invalidated_loggers(
    TCanRemoveLogger can_remove_logger, std::vector<std::string>& removed_loggers)
  {
    // Return ownership so the backend can flush and destroy removed loggers outside _spinlock.
    std::vector<std::unique_ptr<LoggerBase>> loggers_to_destroy;
    if (_has_invalidated_loggers.exchange(false, std::memory_order_acq_rel))
    {
      size_t const removed_loggers_before = removed_loggers.size();

      QUILL_TRY
      {
        LockGuard const lock{_spinlock};

        // In two stages. The names of the loggers that can be removed are copied first, which
        // can fail to allocate: no logger has left the manager by then
        for (auto const& candidate_logger : _loggers)
        {
          if (!candidate_logger->is_valid_logger())
          {
            if (can_remove_logger(candidate_logger.get()))
            {
              removed_loggers.push_back(candidate_logger->get_logger_name());
            }
            else
            {
              // a record that refers to the logger is still pending, it is removed by a later call
              _has_invalidated_loggers.exchange(true, std::memory_order_release);
            }
          }
        }

        loggers_to_destroy.reserve(removed_loggers.size() - removed_loggers_before);

        // Nothing throws from here on. The loggers leave the manager in the order of their names
        size_t next_removed_logger = removed_loggers_before;

        for (auto it = _loggers.begin(); next_removed_logger != removed_loggers.size();)
        {
          if (it->get()->get_logger_name() == removed_loggers[next_removed_logger])
          {
            loggers_to_destroy.push_back(static_cast<std::unique_ptr<LoggerBase>&&>(*it));
            it = _loggers.erase(it);
            ++next_removed_logger;
          }
          else
          {
            ++it;
          }
        }

        if (!loggers_to_destroy.empty())
        {
          _loggers_generation.fetch_add(1, std::memory_order_release);
        }
      }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        // An allocation failed before a logger was removed. A later call removes them
        removed_loggers.resize(removed_loggers_before);
        _has_invalidated_loggers.exchange(true, std::memory_order_release);
        throw;
      }
#endif
    }

    return loggers_to_destroy;
  }

  /***/
  QUILL_NODISCARD bool has_invalidated_loggers() const noexcept
  {
    return _has_invalidated_loggers.load(std::memory_order_acquire);
  }

  /**
   * @return a number that changes when a logger is created, invalidated or removed, for the
   * backend to keep what it derives from the loggers, e.g. the list of their sinks, until then.
   * Never 0.
   */
  QUILL_NODISCARD uint64_t loggers_generation() const noexcept
  {
    return _loggers_generation.load(std::memory_order_acquire);
  }

  /**
   * @return an id that no other call returned, for callers that generate logger names, e.g.
   * CsvWriter. The LoggerManager is shared by every shared library of an application, so the ids
   * are unique across them, which the ids of a counter defined in a header are not.
   */
  QUILL_NODISCARD uint64_t next_unique_logger_id() noexcept
  {
    return _next_unique_logger_id.fetch_add(1, std::memory_order_relaxed);
  }

  // Public for tests. The library calls it with _spinlock held.
  QUILL_ATTRIBUTE_COLD void parse_log_level_from_env()
  {
    constexpr char const* field = "QUILL_LOG_LEVEL";

    std::string value;
    std::optional<LogLevel> env_log_level;
    std::vector<EnvLoggerLevel> env_logger_levels;

#if defined(_MSC_VER)
    size_t len = 0;
    char buf[1024]{};
    errno_t const result = ::getenv_s(&len, buf, sizeof(buf), field);

    if (result == ERANGE)
    {
      QUILL_THROW(
        QuillError{"invalid \"QUILL_LOG_LEVEL\" environment variable value - value is too long"});
    }

    if (result == 0 && len > 0)
    {
      value = buf;
    }
#else // revert to getenv
    char* buf = ::getenv(field);
    if (buf)
    {
      value = buf;
    }
#endif

    QUILL_TRY
    {
      while (!value.empty())
      {
        // Cuts the next entry off the value, without the space that can follow a comma
        std::string entry = value.substr(0, value.find(','));
        value.erase(0, entry.size() + 1);
        entry.erase(0, entry.find_first_not_of(' '));

        // "info" is for all loggers, "net=debug" for the logger "net"
        size_t const equals = entry.rfind('=');
        bool const has_logger_name = (equals != std::string::npos);
        LogLevel const log_level = log_level_from_string(has_logger_name ? entry.substr(equals + 1) : entry);

        if (log_level == LogLevel::Backtrace)
        {
          // set_log_level() rejects it too, but without the name of the environment variable
          QUILL_THROW(QuillError{"LogLevel::Backtrace is only used internally"});
        }

        if (has_logger_name)
        {
          env_logger_levels.push_back({entry.substr(0, equals), log_level});
        }
        else
        {
          env_log_level = log_level;
        }
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(QuillError const& e)
    {
      // Add the environment variable name to the error, otherwise the failure surfaces from
      // the first logger creation with no hint about where the invalid value came from
      QUILL_THROW(
        QuillError{std::string{"invalid \"QUILL_LOG_LEVEL\" environment variable value - "} + e.what()});
    }
#endif

    // Commit only after parsing and validation succeed. If parsing throws, first logger creation
    // can be retried after the environment is corrected without retaining partial state.
    _has_env_log_level = env_log_level.has_value();
    _env_log_level = env_log_level.value_or(LogLevel::None);
    _env_logger_levels.swap(env_logger_levels);
    _env_log_level_parsed = true;
  }

private:
  friend class BackendWorker;

  // Constructed first and so destroyed last: a static object can log in its destructor
  LoggerManager() { (void)ThreadContextManager::instance(); }

  ~LoggerManager() = default;

  /***/
  QUILL_ATTRIBUTE_COLD void _ensure_env_log_level_parsed()
  {
    if (!_env_log_level_parsed)
    {
      parse_log_level_from_env();
    }
  }

  /** Constructs and registers a logger. Called with _spinlock held */
  template <typename TLogger>
  QUILL_NODISCARD LoggerBase* _insert_new_logger(std::string const& logger_name,
                                                 std::vector<std::shared_ptr<Sink>> sinks,
                                                 PatternFormatterOptions const& pattern_formatter_options,
                                                 ClockSourceType clock_source,
                                                 typename TLogger::clock_object_t* clock,
                                                 std::optional<LogLevel> initial_log_level = std::nullopt)
  {
    std::unique_ptr<LoggerBase> new_logger{
      new TLogger{logger_name, static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
                  pattern_formatter_options, clock_source, clock}};

    if (initial_log_level)
    {
      new_logger->set_log_level(*initial_log_level);
    }
    else
    {
      if (_has_env_log_level)
      {
        new_logger->set_log_level(_env_log_level);
      }

      for (EnvLoggerLevel const& env_logger_level : _env_logger_levels)
      {
        if (env_logger_level.logger_name == logger_name)
        {
          new_logger->set_log_level(env_logger_level.log_level);
        }
      }
    }

    LoggerBase* const inserted_logger = new_logger.get();
    _insert_logger(static_cast<std::unique_ptr<LoggerBase>&&>(new_logger));

    return inserted_logger;
  }

  /**
   * @return true for the logger that a CsvWriter or a BinaryWriter created for its records. The
   * writers start the names of their loggers with these prefixes
   */
  QUILL_NODISCARD static bool _is_writer_logger(LoggerBase const& logger_base) noexcept
  {
    std::string const& logger_name = logger_base.get_logger_name();
    return (logger_name.rfind("__csv__", 0) == 0) || (logger_name.rfind("__binary__", 0) == 0);
  }

  /***/
  void _insert_logger(std::unique_ptr<LoggerBase> new_logger)
  {
    new_logger->set_synchronous(_synchronous);

    auto search_it = std::lower_bound(_loggers.begin(), _loggers.end(), new_logger->get_logger_name(),
                                      [](std::unique_ptr<LoggerBase> const& a, std::string const& b)
                                      { return a->get_logger_name() < b; });

    _loggers.insert(search_it, static_cast<std::unique_ptr<LoggerBase>&&>(new_logger));
    _loggers_generation.fetch_add(1, std::memory_order_release);
  }

  /***/
  QUILL_NODISCARD LoggerBase* _find_logger(std::string const& target) const noexcept
  {
    auto search_it = std::lower_bound(_loggers.begin(), _loggers.end(), target,
                                      [](std::unique_ptr<LoggerBase> const& a, std::string const& b)
                                      { return a->get_logger_name() < b; });

    return (search_it != _loggers.end() && search_it->get()->get_logger_name() == target)
      ? search_it->get()
      : nullptr;
  }

private:
  /** The level of one logger in QUILL_LOG_LEVEL */
  struct EnvLoggerLevel
  {
    std::string logger_name;
    LogLevel log_level;
  };

  std::vector<std::unique_ptr<LoggerBase>> _loggers;
  std::atomic<uint64_t> _next_unique_logger_id{0};
  std::atomic<uint64_t> _loggers_generation{1}; /**< Changes with each logger that is added to _loggers, invalidated or erased */
  mutable Spinlock _spinlock;
  std::atomic<bool> _has_invalidated_loggers{false};

  std::vector<EnvLoggerLevel> _env_logger_levels;

  // Not a std::optional: MSVC 19.44 crashes (C1001) emitting the function-local singleton of a
  // class with a std::optional member in a Release build of the named module.
  LogLevel _env_log_level{LogLevel::None};
  bool _has_env_log_level{false};
  bool _env_log_level_parsed{false};
  bool _synchronous{false};
};
} // namespace detail

QUILL_END_NAMESPACE
