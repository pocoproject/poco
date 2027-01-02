/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/Utf8Conv.h"
#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/Sink.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <optional>
#endif

#if !defined(WIN32_LEAN_AND_MEAN)
  #define WIN32_LEAN_AND_MEAN
#endif

#if !defined(NOMINMAX)
  // Mingw already defines this, so no need to redefine
  #define NOMINMAX
#endif

#include <windows.h>

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * The options of WindowsDebuggerSink
 */
class WindowsDebuggerSinkConfig
{
public:
  /**
   * @brief Sets if the sink writes only while a debugger is attached, which is the default. Pass
   * false to also see the log in a tool such as DebugView.
   */
  QUILL_ATTRIBUTE_COLD void set_check_debugger_present(bool value)
  {
    _check_debugger_present = value;
  }

  /**
   * @brief Sets a pattern for this sink, used instead of the pattern of the logger
   */
  QUILL_ATTRIBUTE_COLD void set_override_pattern_formatter_options(std::optional<PatternFormatterOptions> const& options)
  {
    _override_pattern_formatter_options = options;
  }

  /** Getters **/
  QUILL_NODISCARD bool check_debugger_present() const noexcept { return _check_debugger_present; }

  QUILL_NODISCARD std::optional<PatternFormatterOptions> const& override_pattern_formatter_options() const noexcept
  {
    return _override_pattern_formatter_options;
  }

private:
  std::optional<PatternFormatterOptions> _override_pattern_formatter_options;
  bool _check_debugger_present{true};
};

/**
 * @brief A sink that writes to the debugger on Windows, e.g. to the Output window of Visual Studio,
 * with OutputDebugString().
 */
class WindowsDebuggerSink : public Sink
{
public:
  /**
   * @brief Constructs a WindowsDebuggerSink with the given configuration.
   */
  explicit WindowsDebuggerSink(WindowsDebuggerSinkConfig const& config = WindowsDebuggerSinkConfig{})
    : Sink(config.override_pattern_formatter_options()),
      _check_debugger_present(config.check_debugger_present())
  {
  }

  /***/
  ~WindowsDebuggerSink() override = default;

  /***/
  void write_log(LogRecord const& record) override
  {
    if (!_check_debugger_present || ::IsDebuggerPresent())
    {
      ::OutputDebugStringW(detail::utf8_decode(record.log_statement).c_str());
    }
  }

  /** Nothing to flush: write_log() does not buffer */
  void flush_sink(SinkFlushReason) noexcept override {}

private:
  bool _check_debugger_present;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
