/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/TimestampFormatter.h"
#include "quill/bundled/fmt/format.h"
#include "quill/core/Attributes.h"
#include "quill/core/BufferUtilities.h"
#include "quill/core/ByteScan.h"
#include "quill/core/Common.h"
#include "quill/core/Filesystem.h"
#include "quill/core/MacroMetadata.h" // IWYU pragma: export
#include "quill/sinks/BinaryRecord.h"
#include "quill/sinks/FileSink.h" // IWYU pragma: export
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/StreamSink.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <chrono>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <filesystem>
  #include <string>
  #include <string_view>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

namespace detail
{
/** Appends `value` as the inside of a quoted value, see append_logfmt_value() */
QUILL_ATTRIBUTE_HOT inline void append_logfmt_escaped(fmtquill::memory_buffer& out, std::string_view value)
{
  char const* const data = value.data();
  size_t const size = value.size();
  size_t run_begin{0};

  for (size_t pos = find_logfmt_escape_byte(data, 0, size); pos < size;
       pos = find_logfmt_escape_byte(data, pos, size))
  {
    append_to_buffer(out, std::string_view{data + run_begin, pos - run_begin});

    char const byte = data[pos];

    if ((byte == '"') || (byte == '\\'))
    {
      char const escaped[2] = {'\\', byte};
      append_to_buffer(out, std::string_view{escaped, 2});
    }
    else if (byte == '\n')
    {
      append_to_buffer(out, std::string_view{"\\n"});
    }
    else if (byte == '\r')
    {
      append_to_buffer(out, std::string_view{"\\r"});
    }
    else if (byte == '\t')
    {
      append_to_buffer(out, std::string_view{"\\t"});
    }
    else
    {
      constexpr char hex_digits[] = "0123456789abcdef";
      auto const code = static_cast<unsigned char>(byte);
      char const escaped[6] = {
        '\\', 'u', '0', '0', hex_digits[code >> 4u], hex_digits[code & 0xFu]};
      append_to_buffer(out, std::string_view{escaped, 6});
    }

    run_begin = ++pos;
  }

  append_to_buffer(out, std::string_view{data + run_begin, size - run_begin});
}

/**
 * Appends `value` as a logfmt value: as it is, or in double quotes when it is empty or has a space,
 * '=', '"' or a control character. Within the quotes, double quotes, backslashes, new lines, tabs
 * and carriage returns are escaped with a backslash and the other control characters as \\u00XX.
 * The other bytes, e.g. of UTF-8, are written as they are.
 */
QUILL_ATTRIBUTE_HOT inline void append_logfmt_value(fmtquill::memory_buffer& out, std::string_view value)
{
  if (!value.empty() && (find_logfmt_quoted_byte(value.data(), 0, value.size()) == value.size()))
  {
    append_to_buffer(out, value);
    return;
  }

  out.push_back('"');
  append_logfmt_escaped(out, value);
  out.push_back('"');
}

/**
 * @return `key` with each byte that a logfmt key cannot have, a space, a control character, '='
 * or '"', replaced by '_', e.g. a LOGJ_ argument `f(a, b)` becomes `f(a,_b)`, and "_" for an empty
 * key
 */
QUILL_NODISCARD inline std::string sanitize_logfmt_key(std::string_view key)
{
  std::string sanitized{key.empty() ? std::string_view{"_"} : key};

  for (size_t pos = find_logfmt_quoted_byte(sanitized.data(), 0, sanitized.size());
       pos < sanitized.size(); pos = find_logfmt_quoted_byte(sanitized.data(), pos + 1, sanitized.size()))
  {
    sanitized[pos] = '_';
  }

  return sanitized;
}

/**
 * Writes each record as a logfmt line, e.g.
 * `time=2026-12-02T09:30:15.123456789Z level=INFO logger=app caller=main.cpp:42 thread=4127
 * msg="Request 7 done" request_id=7`
 */
template <typename TBase>
class LogfmtSink : public TBase
{
public:
  using base_type = TBase;

  /** Inherit base constructors **/
  using base_type::base_type;

  ~LogfmtSink() override = default;

  /**
   * @brief Writes the record as a logfmt line.
   * @param record the log record
   */
  QUILL_ATTRIBUTE_HOT void write_log(LogRecord const& record) override
  {
    if (!_logfmt_line_ready)
    {
      _format_logfmt_line(record);
    }

    _logfmt_line_ready = false;

    LogRecord logfmt_record = record;
    logfmt_record.log_statement = std::string_view{_logfmt_line.data(), _logfmt_line.size()};
    base_type::write_log(logfmt_record);
  }

  /**
   * @brief Ignores the record. The bytes of a binary record are not text, so a logger can have a
   * logfmt sink for its log statements next to a file sink for its binary records.
   */
  QUILL_ATTRIBUTE_HOT void write_binary(BinaryRecord const& /* record */) override {}

protected:
  QUILL_NODISCARD size_t estimate_write_size(LogRecord const& record) override
  {
    _format_logfmt_line(record);
    _logfmt_line_ready = true;
    return _logfmt_line.size();
  }

  void discard_write_estimate() noexcept { _logfmt_line_ready = false; }

private:
  QUILL_ATTRIBUTE_HOT void _format_logfmt_line(LogRecord const& record)
  {
    _logfmt_line.clear();
    _renamed_keys.clear();

    append_to_buffer(_logfmt_line, std::string_view{"time="});
    size_t const timestamp_size = _timestamp_formatter.prepare_timestamp(
      std::chrono::nanoseconds{static_cast<int64_t>(record.log_timestamp)});
    size_t const timestamp_offset = _logfmt_line.size();
    _logfmt_line.try_resize(timestamp_offset + timestamp_size);
    _timestamp_formatter.write_timestamp(_logfmt_line.data() + timestamp_offset);

    // The Z of UTC is written with the next key rather than by the timestamp formatter, which saves
    // it a second part to update
    append_to_buffer(_logfmt_line, std::string_view{"Z level="});
    append_logfmt_value(_logfmt_line, record.log_level_description);
    append_to_buffer(_logfmt_line, std::string_view{" logger="});
    append_logfmt_value(_logfmt_line, record.logger_name);
    append_to_buffer(_logfmt_line, std::string_view{" caller="});
    append_logfmt_value(_logfmt_line, record.log_metadata->short_source_location());
    append_to_buffer(_logfmt_line, std::string_view{" thread="});
    append_logfmt_value(_logfmt_line, record.thread_id);
    append_to_buffer(_logfmt_line, std::string_view{" msg="});
    append_logfmt_value(_logfmt_line, record.log_message);

    if (char const* const tags = record.log_metadata->tags())
    {
      _append_tags(tags);
    }

    if (record.named_args)
    {
      _append_fields(record, *record.named_args);
    }

    if (record.mdc_fields)
    {
      _append_fields(record, *record.mdc_fields);
    }

    _logfmt_line.push_back('\n');
  }

  /** Appends the tags of a log statement, if it has any, e.g. ` tags=net,tls` */
  void _append_tags(std::string_view tags)
  {
    if (tags.empty())
    {
      return;
    }

    std::string value{take_tag(tags)};
    while (!tags.empty())
    {
      value += ',';
      value += take_tag(tags);
    }

    append_to_buffer(_logfmt_line, std::string_view{" tags="});
    append_logfmt_value(_logfmt_line, value);
  }

  /** Appends each of `fields`, the named arguments or the MDC fields of `record`, as ` key=value` */
  QUILL_ATTRIBUTE_HOT void _append_fields(LogRecord const& record,
                                          std::vector<std::pair<std::string, std::string>> const& fields)
  {
    // Not a structured binding, see JsonSink::_append_json_named_args()
    for (std::pair<std::string, std::string> const& field : fields)
    {
      std::string_view key{field.first};
      bool const is_argument_name = (&fields == record.mdc_fields) && _has_name(record.named_args, key);

      if (QUILL_UNLIKELY(is_argument_name || !_is_written_as_is(key)))
      {
        key = _rename_key(record, key);
      }

      _logfmt_line.push_back(' ');
      append_to_buffer(_logfmt_line, key);
      _logfmt_line.push_back('=');
      append_logfmt_value(_logfmt_line, field.second);
    }
  }

  /**
   * @return the key for an argument or MDC field that the line cannot write under its own name: the
   * name is empty, has a byte that a key cannot have or is the key of a field of every line, or an
   * MDC field has the name of an argument. The key is sanitize_logfmt_key() of `name`, with the
   * first of `_1`, `_2`, ... that no other key of the line has when another key has it. It is valid
   * until the next call.
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD std::string_view _rename_key(LogRecord const& record, std::string_view name)
  {
    // The names of the arguments and of the MDC fields cover each key written as it is
    auto const is_taken = [this, &record](std::string_view key)
    {
      return _is_reserved_key(key) || _has_name(record.named_args, key) ||
        _has_name(record.mdc_fields, key) ||
        (std::find(_renamed_keys.begin(), _renamed_keys.end(), key) != _renamed_keys.end());
    };

    std::string unique_key{sanitize_logfmt_key(name)};
    size_t const key_size{unique_key.size()};

    for (size_t suffix{1}; is_taken(unique_key); ++suffix)
    {
      unique_key.resize(key_size);
      unique_key += '_';
      unique_key += std::to_string(suffix);
    }

    return _renamed_keys.emplace_back(std::move(unique_key));
  }

  /** @return true when one of `fields`, the arguments or MDC fields of a record, is named `name` */
  QUILL_NODISCARD static bool _has_name(std::vector<std::pair<std::string, std::string>> const* fields,
                                        std::string_view name) noexcept
  {
    return fields &&
      std::any_of(fields->begin(), fields->end(),
                  [name](auto const& field) { return field.first == name; });
  }

  /** @return true for a name that can be a key and is not the key of a field of the line */
  QUILL_NODISCARD static bool _is_written_as_is(std::string_view name) noexcept
  {
    return !name.empty() && (find_logfmt_quoted_byte(name.data(), 0, name.size()) == name.size()) &&
      !_is_reserved_key(name);
  }

  /** @return true for the keys of the fields that every line has, and of the tags */
  QUILL_NODISCARD static bool _is_reserved_key(std::string_view key) noexcept
  {
    // memcmp() of a known size is compared inline, where string_view's operator== can be a call
    auto const equals = [key](std::string_view reserved_key)
    {
      return (key.size() == reserved_key.size()) &&
        (std::memcmp(key.data(), reserved_key.data(), reserved_key.size()) == 0);
    };

    return equals("time") || equals("level") || equals("logger") || equals("caller") ||
      equals("thread") || equals("msg") || equals("tags");
  }

  /** RFC 3339 in UTC with nanoseconds, e.g. 2026-12-02T09:30:15.123456789, without the Z of UTC */
  TimestampFormatter _timestamp_formatter{"%Y-%m-%dT%H:%M:%S.%Qns", Timezone::GmtTime};
  fmtquill::memory_buffer _logfmt_line;
  std::vector<std::string> _renamed_keys;
  bool _logfmt_line_ready{false};
};
} // namespace detail

QUILL_END_EXPORT

QUILL_BEGIN_EXPORT

/**
 * Writes each record to a file as one logfmt line of space-separated key=value pairs: `time`,
 * `level`, `logger`, `caller`, `thread` and `msg`, the formatted message, then `tags`, if the log
 * statement has any, and each named argument and each MDC field of the thread as its own key. The
 * pattern formatter does not apply.
 * `quill::RotatingSink<quill::LogfmtFileSink>` of quill/sinks/RotatingSink.h rotates the file.
 */
class LogfmtFileSink : public detail::LogfmtSink<FileSink>
{
public:
  explicit LogfmtFileSink(fs::path const& filename, FileSinkConfig const& config = FileSinkConfig{},
                          FileEventNotifier file_event_notifier = FileEventNotifier{}, bool do_fopen = true,
                          std::chrono::system_clock::time_point start_time = std::chrono::system_clock::now())
    : detail::LogfmtSink<FileSink>(filename, config, std::move(file_event_notifier), do_fopen, start_time)
  {
  }

  ~LogfmtFileSink() override = default;

protected:
  /** Binary records are ignored, so they contribute no bytes to size rotation. */
  QUILL_NODISCARD constexpr size_t binary_write_size(BinaryRecord const&) const noexcept
  {
    return 0;
  }
};

/**
 * Writes each record to stdout or stderr as one logfmt line, as LogfmtFileSink does
 */
class LogfmtConsoleSink : public detail::LogfmtSink<StreamSink>
{
public:
  /** Writes the records to stdout */
  LogfmtConsoleSink() : LogfmtConsoleSink("stdout") {}

  /**
   * @param stream "stdout" or "stderr", e.g. for a program that writes its results to stdout
   * @throws QuillError if the stream has another name
   */
  explicit LogfmtConsoleSink(std::string const& stream)
    : detail::LogfmtSink<StreamSink>(detail::validated_console_stream(stream), nullptr)
  {
  }

  ~LogfmtConsoleSink() override = default;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
