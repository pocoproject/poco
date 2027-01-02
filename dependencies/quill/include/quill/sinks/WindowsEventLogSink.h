/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/Utf8Conv.h"
#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h"
#include "quill/core/QuillError.h"
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/Sink.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <string>
#endif

#if !defined(WIN32_LEAN_AND_MEAN)
  #define WIN32_LEAN_AND_MEAN
#endif

#if !defined(NOMINMAX)
  // Mingw already defines this, so no need to redefine
  #define NOMINMAX
#endif

#include <windows.h>

#if defined(_MSC_VER)
  // CMake links it by default, other build systems do not
  #pragma comment(lib, "advapi32")
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * The options of WindowsEventLogSink
 */
class WindowsEventLogSinkConfig
{
public:
  /**
   * @brief Sets the ID of the events, 1000 by default
   */
  QUILL_ATTRIBUTE_COLD void set_event_id(uint32_t event_id) { _event_id = event_id; }

  /**
   * @brief Sets if an event has the whole line in the pattern of the logger, or only the message,
   * which is the default: the event has its own time and level.
   */
  QUILL_ATTRIBUTE_COLD void set_format_message(bool format_message)
  {
    _format_message = format_message;
  }

  /** Getters **/
  QUILL_NODISCARD uint32_t event_id() const noexcept { return _event_id; }
  QUILL_NODISCARD bool should_format_message() const noexcept { return _format_message; }

private:
  uint32_t _event_id{1000};
  bool _format_message{false};
};

/**
 * @brief A sink that writes events to the Windows Event Log: errors, warnings, and information for
 * the levels below them. An event has at most 31,000 characters, the rest of a message is cut.
 *
 * Events go to the Application log, unless the event source is registered for another one. Register
 * it once with administrator rights, e.g. in the installer: the Event Viewer otherwise shows a note
 * that the description of the event cannot be found, followed by the message.
 */
class WindowsEventLogSink : public Sink
{
public:
  /**
   * @param source the event source, typically the name of the program
   * @param config the options
   * @throws QuillError if Windows rejects the source, e.g. an empty one
   */
  explicit WindowsEventLogSink(std::string const& source,
                               WindowsEventLogSinkConfig const& config = WindowsEventLogSinkConfig{})
    : _event_source(::RegisterEventSourceW(nullptr, detail::utf8_decode(source).c_str())), _config(config)
  {
    if (!_event_source)
    {
      QUILL_THROW(QuillError{"Cannot open event source \"" + source +
                             "\". GetLastError: " + std::to_string(::GetLastError())});
    }
  }

  /***/
  ~WindowsEventLogSink() override { ::DeregisterEventSource(_event_source); }

  /**
   * @throws QuillError if the event cannot be written, e.g. to a full log
   */
  void write_log(LogRecord const& record) override
  {
    std::wstring text =
      detail::utf8_decode(_config.should_format_message() ? record.log_statement : record.log_message);

    // Windows drops an event over 64 KB without an error, and the names of the source and of the
    // computer are a part of it
    constexpr size_t max_text_size{31'000};

    if (text.size() > max_text_size)
    {
      text.resize(max_text_size);
    }

    LPCWSTR strings[]{text.c_str()};

    if (!::ReportEventW(_event_source, _event_type(record.log_level), 0, _config.event_id(),
                        nullptr, 1, 0, strings, nullptr))
    {
      QUILL_THROW_OR_RETURN(
        QuillError{"Cannot write to the Event Log. GetLastError: " + std::to_string(::GetLastError())});
    }
  }

  /** Nothing to flush: write_log() does not buffer */
  void flush_sink(SinkFlushReason) noexcept override {}

private:
  /***/
  QUILL_NODISCARD static WORD _event_type(LogLevel log_level) noexcept
  {
    if ((log_level == LogLevel::Error) || (log_level == LogLevel::Critical))
    {
      return EVENTLOG_ERROR_TYPE;
    }

    return (log_level == LogLevel::Warning) ? EVENTLOG_WARNING_TYPE : EVENTLOG_INFORMATION_TYPE;
  }

  HANDLE _event_source;
  WindowsEventLogSinkConfig _config;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
