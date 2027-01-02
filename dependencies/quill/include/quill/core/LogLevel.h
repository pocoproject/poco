/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/QuillError.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <string>
  #include <string_view>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * Log level enum.
 *
 * The TraceL* levels form a trace-only verbosity band:
 * - TraceL3 is the most detailed trace level
 * - TraceL2 is the middle trace level
 * - TraceL1 is the least detailed trace level
 */
enum class LogLevel : uint8_t
{
  TraceL3,
  TraceL2,
  TraceL1,
  Debug,
  Info,
  Notice,
  Warning,
  Error,
  Critical,
  Backtrace, /**< This is only used for backtrace logging. Should not be set by the user. */
  None
};

inline constexpr size_t LogLevelCount = static_cast<size_t>(LogLevel::None) + 1u;

/** @private LogLevel::None for the log macros, which also work after X11 headers define a macro None */
inline constexpr LogLevel LogLevelNone{LogLevel::None};

QUILL_END_EXPORT

namespace detail
{
/** Out of line so that log_level_to_string() stays small enough to inline */
[[noreturn]] QUILL_ATTRIBUTE_COLD QUILL_NOINLINE inline void throw_invalid_log_level(uint32_t log_level)
{
  std::string const error_msg = "Invalid log level value \"" + std::to_string(log_level) + "\"";
  QUILL_THROW(QuillError{error_msg});
}

QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline std::string_view log_level_to_string(LogLevel log_level,
                                                                                std::string const* log_levels_strings,
                                                                                size_t log_levels_strings_size)
{
  auto const log_lvl = static_cast<uint32_t>(log_level);

  if (QUILL_UNLIKELY(log_lvl >= static_cast<uint32_t>(log_levels_strings_size)))
  {
    throw_invalid_log_level(log_lvl);
  }

  return log_levels_strings[log_lvl];
}
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * Converts a string to a LogLevel enum value
 * @param log_level the log level string to convert, in any letter case: "tracel3" (or "trace_l3"
 * or "trace"), "tracel2" (or "trace_l2"), "tracel1" (or "trace_l1"), "debug", "info", "notice",
 * "warning" (or "warn"), "error" (or "err"), "critical", "backtrace", "none" (or "off")
 * TraceL3 is the most detailed trace level, while TraceL1 is the least detailed trace level.
 * @return the corresponding LogLevel enum value
 */
QUILL_NODISCARD inline LogLevel log_level_from_string(std::string log_level)
{
  // Convert to lowercase. Only ASCII letters: std::tolower() follows the locale, which in Turkish
  // has no lowercase 'i' for 'I'
  for (char& c : log_level)
  {
    if ((c >= 'A') && (c <= 'Z'))
    {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }

  if (log_level == "tracel3" || log_level == "trace_l3" || log_level == "trace")
  {
    return LogLevel::TraceL3;
  }

  if (log_level == "tracel2" || log_level == "trace_l2")
  {
    return LogLevel::TraceL2;
  }

  if (log_level == "tracel1" || log_level == "trace_l1")
  {
    return LogLevel::TraceL1;
  }

  if (log_level == "debug")
  {
    return LogLevel::Debug;
  }

  if (log_level == "info")
  {
    return LogLevel::Info;
  }

  if (log_level == "notice")
  {
    return LogLevel::Notice;
  }

  if (log_level == "warning" || log_level == "warn")
  {
    return LogLevel::Warning;
  }

  if (log_level == "error" || log_level == "err")
  {
    return LogLevel::Error;
  }

  if (log_level == "critical")
  {
    return LogLevel::Critical;
  }

  if (log_level == "backtrace")
  {
    return LogLevel::Backtrace;
  }

  if (log_level == "none" || log_level == "off")
  {
    return LogLevel::None;
  }

  std::string const error_msg = "LogLevel enum value does not exist for \"" + log_level + "\"";
  QUILL_THROW(QuillError{error_msg});
}

QUILL_END_EXPORT

QUILL_END_NAMESPACE
