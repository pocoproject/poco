/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/TimestampFormatter.h"
#include "quill/core/Attributes.h"
#include "quill/core/BufferUtilities.h"
#include "quill/core/ByteScan.h"
#include "quill/core/Common.h"
#include "quill/core/Filesystem.h"
#include "quill/core/LogLevel.h"
#include "quill/core/MacroMetadata.h" // IWYU pragma: export
#include "quill/core/QuillError.h"
#include "quill/sinks/BinaryRecord.h"
#include "quill/sinks/FileSink.h" // IWYU pragma: export
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/StreamSink.h"

#include "quill/bundled/fmt/format.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <array>
  #include <chrono>
  #include <cstdint>
  #include <cstring>
  #include <filesystem>
  #include <limits>
  #include <memory>
  #include <string>
  #include <string_view>
  #include <type_traits>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * The layout of the records of JsonFileSink, JsonConsoleSink and RotatingJsonFileSink: the key of
 * each field, the names of the log levels and how the timestamp is written. The default layout is
 * `{"timestamp":"2026-11-28T23:28:12.713818483Z","file_name":"main.cpp","line":"25",
 * "thread_id":"546036","logger":"app","level":"INFO","message":"POST returned 200",
 * "mdc":{"user":"alice"},"tags":["net"],"method":"POST","status":200}`, with the fields of
 * Logger::set_mdc() and the tags of the log statement, if there are any, and its named arguments
 * last. Log viewers and collectors read this layout as it is.
 *
 * A sink created with a JsonSinkConfig writes its layout in place of generate_json_message(). The
 * keys that it writes must differ and the message key cannot be empty, or creating the sink throws
 * QuillError. A named argument with one of the keys gets the first of `_1`, `_2`, ... that makes
 * its key differ from the others.
 */
class JsonSinkConfig
{
public:
  /** How the timestamp of a record is written */
  enum class TimestampFormat : uint8_t
  {
    /** The nanoseconds since epoch, e.g. "1795908492713818483" */
    EpochNanoseconds,

    /**
     * RFC 3339 in UTC with nanoseconds, e.g. "2026-11-28T23:28:12.713818483Z", of the timestamp
     * as nanoseconds since the Unix epoch: a custom clock with another epoch shows another date.
     * The default
     */
    Rfc3339Utc
  };

  /**
   * @brief Sets the key of the timestamp, "timestamp" by default. An empty key leaves the field
   * out, as it does for the keys of the other fields except the message.
   * @param key The key.
   */
  QUILL_ATTRIBUTE_COLD void set_timestamp_key(std::string key) { _timestamp_key = std::move(key); }

  /**
   * @brief Sets the key of the file name of the log statement, "file_name" by default.
   * @param key The key, or empty to leave the field out.
   */
  QUILL_ATTRIBUTE_COLD void set_file_name_key(std::string key) { _file_name_key = std::move(key); }

  /**
   * @brief Sets the key of the line of the log statement, "line" by default.
   * @param key The key, or empty to leave the field out.
   */
  QUILL_ATTRIBUTE_COLD void set_line_key(std::string key) { _line_key = std::move(key); }

  /**
   * @brief Sets the key of the id of the thread that logged, "thread_id" by default.
   * @param key The key, or empty to leave the field out.
   */
  QUILL_ATTRIBUTE_COLD void set_thread_id_key(std::string key) { _thread_id_key = std::move(key); }

  /**
   * @brief Sets the key of the logger name, "logger" by default.
   * @param key The key, or empty to leave the field out.
   */
  QUILL_ATTRIBUTE_COLD void set_logger_key(std::string key) { _logger_key = std::move(key); }

  /**
   * @brief Sets the key of the log level, "level" by default.
   * @param key The key, or empty to leave the field out.
   */
  QUILL_ATTRIBUTE_COLD void set_log_level_key(std::string key) { _log_level_key = std::move(key); }

  /**
   * @brief Sets the key of the formatted message, "message" by default. Every record has a message,
   * so a sink with an empty key throws QuillError.
   * @param key The key.
   */
  QUILL_ATTRIBUTE_COLD void set_message_key(std::string key) { _message_key = std::move(key); }

  /**
   * @brief Sets the key of an additional field with the format string of a log statement whose
   * arguments have names, e.g. to group the records of one statement. Empty by default.
   * @param key The key, or empty to leave the field out.
   */
  QUILL_ATTRIBUTE_COLD void set_template_key(std::string key) { _template_key = std::move(key); }

  /**
   * Sets the key of the nested object with the thread's MDC fields, "mdc" by default, or empty to
   * leave them out. A record without MDC fields has no such object.
   */
  QUILL_ATTRIBUTE_COLD void set_mdc_key(std::string key) { _mdc_key = std::move(key); }

  /**
   * Sets the key of the array with the tags of the log statement, "tags" by default, or empty to
   * leave them out. A record without tags has no such array.
   */
  QUILL_ATTRIBUTE_COLD void set_tags_key(std::string key) { _tags_key = std::move(key); }

  /**
   * @brief Sets the name of a log level in the records of the sink, e.g. "WARN" for
   * LogLevel::Warning. A level without one has the name that the backend gives it, see
   * BackendOptions::log_level_descriptions.
   * @param log_level The log level.
   * @param description The name, or empty for the one of the backend.
   */
  QUILL_ATTRIBUTE_COLD void set_log_level_description(LogLevel log_level, std::string description)
  {
    _log_level_descriptions[static_cast<size_t>(log_level)] = std::move(description);
  }

  /**
   * @brief Sets how the timestamp is written, TimestampFormat::Rfc3339Utc by default.
   * @param timestamp_format The format.
   */
  QUILL_ATTRIBUTE_COLD void set_timestamp_format(TimestampFormat timestamp_format)
  {
    _timestamp_format = timestamp_format;
  }

  /**
   * @brief Sets whether the named arguments that are numbers or bools are written without quotes,
   * e.g. "status":200 rather than "status":"200". True by default.
   * @note Only a precision and the types d, e, f, g, E, F and G keep a value a number, e.g.
   * "{ratio:.2f}".
   * With any other format, e.g. "{status:x}" or "{status:04}", it stays a string, and so do "nan"
   * and "inf", and the named arguments after the first 64 of a statement.
   * @param typed_values False to write every value as a string.
   */
  QUILL_ATTRIBUTE_COLD void set_typed_values(bool typed_values) { _typed_values = typed_values; }

  /** Getters **/
  QUILL_NODISCARD std::string const& timestamp_key() const noexcept { return _timestamp_key; }
  QUILL_NODISCARD std::string const& file_name_key() const noexcept { return _file_name_key; }
  QUILL_NODISCARD std::string const& line_key() const noexcept { return _line_key; }
  QUILL_NODISCARD std::string const& thread_id_key() const noexcept { return _thread_id_key; }
  QUILL_NODISCARD std::string const& logger_key() const noexcept { return _logger_key; }
  QUILL_NODISCARD std::string const& log_level_key() const noexcept { return _log_level_key; }
  QUILL_NODISCARD std::string const& message_key() const noexcept { return _message_key; }
  QUILL_NODISCARD std::string const& template_key() const noexcept { return _template_key; }
  QUILL_NODISCARD std::string const& mdc_key() const noexcept { return _mdc_key; }
  QUILL_NODISCARD std::string const& tags_key() const noexcept { return _tags_key; }
  QUILL_NODISCARD std::string const& log_level_description(LogLevel log_level) const noexcept
  {
    return _log_level_descriptions[static_cast<size_t>(log_level)];
  }
  QUILL_NODISCARD TimestampFormat timestamp_format() const noexcept { return _timestamp_format; }
  QUILL_NODISCARD bool typed_values() const noexcept { return _typed_values; }

private:
  std::string _timestamp_key{"timestamp"};
  std::string _file_name_key{"file_name"};
  std::string _line_key{"line"};
  std::string _thread_id_key{"thread_id"};
  std::string _logger_key{"logger"};
  std::string _log_level_key{"level"};
  std::string _message_key{"message"};
  std::string _template_key;
  std::string _mdc_key{"mdc"};
  std::string _tags_key{"tags"};
  std::array<std::string, LogLevelCount> _log_level_descriptions;
  TimestampFormat _timestamp_format{TimestampFormat::Rfc3339Utc};
  bool _typed_values{true};
};

namespace detail
{
/**
 * Appends the fields of a record in the layout of a JsonSinkConfig, see JsonSink. A sink reaches
 * it through this class, so that a sink without a JsonSinkConfig compiles none of its code
 */
class JsonLayout
{
public:
  virtual ~JsonLayout() = default;

  /**
   * Appends the fields of `record` to `json_message`, as generate_json_message() does in its layout
   */
  virtual void append_fields(fmtquill::memory_buffer& json_message, LogRecord const& record,
                             std::string_view message_format) = 0;
};

template <typename TBase>
class JsonSink : public TBase
{
public:
  using base_type = TBase;

  /** Inherit base constructors **/
  using base_type::base_type;

  ~JsonSink() override = default;

  /**
   * @brief Writes the record as a JSON line.
   * @param record the log record
   */
  QUILL_ATTRIBUTE_HOT void write_log(LogRecord const& record) override
  {
    if (!_json_message_ready)
    {
      char const* const message_format = _normalized_message_format(record);

      _json_message.clear();
      _append_json_fields(record, message_format);
      append_to_buffer(_json_message, std::string_view{"}\n"});
    }

    _json_message_ready = false;

    LogRecord json_record = record;
    json_record.log_message = std::string_view{};
    json_record.log_statement = std::string_view{_json_message.data(), _json_message.size()};
    base_type::write_log(json_record);
  }

  /**
   * Generates a JSON-formatted log message.
   *
   * This function creates the default JSON structure for log messages, including the timestamp,
   * file name, line number, thread information, logger name, log level, and message content.
   *
   * It is designed to be customizable by overriding in derived classes. Users can provide their own
   * implementation to generate a log message in a custom format or to include additional fields.
   *
   * `record.log_message` is the formatted message and `message_format` the format string of the log
   * statement.
   *
   * To change named arguments, e.g. to mask one, pass a copy of the record with other `named_args`
   * to this function. Set its `log_message`, which has the original values, e.g. to
   * `message_format`, and `unquoted_named_args` to 0, as the new values may not be numbers.
   */
  QUILL_ATTRIBUTE_HOT virtual void generate_json_message(LogRecord const& record, char const* /* message_format */)
  {
    MacroMetadata const* const log_metadata = record.log_metadata;
    std::vector<std::pair<std::string, std::string>> const* const named_args = record.named_args;

    append_to_buffer(_json_message, std::string_view{"{\"timestamp\":\""});
    _append_rfc3339(_json_message, _timestamp_formatter, record.log_timestamp);
    append_to_buffer(_json_message, std::string_view{"\",\"file_name\":\""});
    append_json_escaped(_json_message, log_metadata->file_name());
    append_to_buffer(_json_message, std::string_view{"\",\"line\":\""});
    append_json_escaped(_json_message, log_metadata->line());
    append_to_buffer(_json_message, std::string_view{"\",\"thread_id\":\""});
    append_json_escaped(_json_message, record.thread_id);
    append_to_buffer(_json_message, std::string_view{"\",\"logger\":\""});
    append_json_escaped(_json_message, record.logger_name);
    append_to_buffer(_json_message, std::string_view{"\",\"level\":\""});
    append_json_escaped(_json_message, record.log_level_description);
    append_to_buffer(_json_message, std::string_view{"\",\"message\":\""});
    append_json_escaped(_json_message, record.log_message);
    append_to_buffer(_json_message, std::string_view{"\""});

    if (record.mdc_fields && !record.mdc_fields->empty())
    {
      _append_json_mdc(_json_message, std::string_view{",\"mdc\":"}, *record.mdc_fields);
    }

    if (log_metadata->tags())
    {
      _append_json_tags(_json_message, std::string_view{",\"tags\":["}, log_metadata->tags());
    }

    // Add args as key-values
    if (named_args)
    {
      _append_json_named_args(
        _json_message, *named_args, [](std::string_view key) { return _is_reserved_json_key(key); },
        record.unquoted_named_args);
    }
  }

  /**
   * @brief Ignores the record. The bytes of a binary record are not JSON, so a logger can have a
   * JSON sink for its log statements next to a file sink for its binary records.
   */
  QUILL_ATTRIBUTE_HOT void write_binary(BinaryRecord const& /* record */) override {}

protected:
  QUILL_NODISCARD size_t estimate_write_size(LogRecord const& record) override
  {
    _json_message.clear();

    char const* const message_format = _normalized_message_format(record);
    _append_json_fields(record, message_format);

    append_to_buffer(_json_message, std::string_view{"}\n"});
    _json_message_ready = true;
    return _json_message.size();
  }

  void discard_write_estimate() noexcept { _json_message_ready = false; }

  /**
   * Writes the records in the layout of `config` rather than with generate_json_message(). The
   * constructors of the JSON sinks that take a JsonSinkConfig call it.
   * @throws QuillError if two fields that the layout writes have the same key, or if the message
   * key is empty
   */
  void _set_json_sink_config(JsonSinkConfig const& config)
  {
    _json_layout = std::make_unique<ConfiguredJsonLayout>(config);
  }

  QUILL_NODISCARD char const* _normalized_message_format(LogRecord const& record)
  {
    MacroMetadata const* const log_metadata = record.log_metadata;
    std::vector<std::pair<std::string, std::string>> const* const named_args = record.named_args;
    std::string_view const log_message = record.log_message;

    std::string_view const message_format{log_metadata->message_format(), log_metadata->message_format_size()};
    if (!log_metadata->is_rate_limited() &&
        (log_metadata->has_json_safe_format() || (message_format.find('\n') == std::string_view::npos)))
    {
      return message_format.data();
    }

    _format.assign(message_format.data(), message_format.size());

    if (log_metadata->is_rate_limited())
    {
      if (log_metadata->has_named_args())
      {
        std::string_view occurrence_key{"occurred"};
        if (named_args && !named_args->empty())
        {
          occurrence_key = named_args->back().first;
        }

        _format += " ({";
        _format.append(occurrence_key.data(), occurrence_key.size());
        _format += "}x)";
      }
      else
      {
        // Positional events intentionally have no structured argument vector carrying the
        // occurrence count. Preserve the complete rendered message instead of producing a mixed
        // manual/automatic indexing template such as "{1} {0} ({}x)".
        _format.assign(log_message.data(), log_message.size());
      }
    }

    // Keep the JSON message template on one line.
    std::replace(_format.begin(), _format.end(), '\n', ' ');

    return _format.data();
  }

  QUILL_NODISCARD static bool _is_reserved_json_key(std::string_view key) noexcept
  {
    return (key == "timestamp") || (key == "file_name") || (key == "line") ||
      (key == "thread_id") || (key == "logger") || (key == "level") || (key == "message") ||
      (key == "mdc") || (key == "tags");
  }

  /**
   * Appends the format string of a log statement, escaped unless it was found to need no escape
   * when the metadata was constructed, at compile time for the logging macros
   */
  static void _append_json_message_format(fmtquill::memory_buffer& out, MacroMetadata const& log_metadata,
                                          std::string_view message_format)
  {
    if ((message_format.data() == log_metadata.message_format()) && log_metadata.has_json_safe_format())
    {
      append_to_buffer(out, message_format);
    }
    else
    {
      append_json_escaped(out, message_format);
    }
  }

  /** As above, for the message format that generate_json_message() receives */
  void _append_json_message_format(fmtquill::memory_buffer& out, MacroMetadata const& log_metadata,
                                   char const* message_format) const
  {
    _append_json_message_format(out, log_metadata, _message_format_view(log_metadata, message_format));
  }

  /**
   * The format string of the message with its full length, which can contain NUL bytes: the
   * sink's own rewritten format, the metadata's format, or a C string from elsewhere
   */
  QUILL_NODISCARD std::string_view _message_format_view(MacroMetadata const& metadata, char const* message_format) const
  {
    if (message_format == _format.data())
    {
      return _format;
    }
    return (message_format == metadata.message_format())
      ? std::string_view{message_format, metadata.message_format_size()}
      : std::string_view{message_format};
  }

  /**
   * Appends a `,"key":"value"` field for each named argument. A key that `is_field_key` finds among
   * the fields of the record gets the first of `_1`, `_2` and so on that neither a
   * field nor another named argument has
   * @param unquoted_args bit i is set for a value without quotes, see LogRecord::unquoted_named_args
   */
  template <typename TIsFieldKey>
  QUILL_ATTRIBUTE_HOT static void _append_json_named_args(
    fmtquill::memory_buffer& out, std::vector<std::pair<std::string, std::string>> const& named_args,
    TIsFieldKey const& is_field_key, uint64_t const unquoted_args = 0)
  {
    size_t const args_offset = out.size();
    uint64_t unquoted = unquoted_args;
    // Not a structured binding: MSVC compiles this in the program that imports the module, where it
    // does not find std::get
    for (std::pair<std::string, std::string> const& named_arg : named_args)
    {
      std::string const& key = named_arg.first;
      append_to_buffer(out, std::string_view{",\""});

      if (QUILL_UNLIKELY(is_field_key(key)))
      {
        std::string const unique_key = _unique_named_arg_key(
          key,
          [&](std::string_view candidate)
          {
            return is_field_key(candidate) ||
              std::any_of(named_args.begin(), named_args.end(),
                          [candidate](auto const& arg) { return arg.first == candidate; });
          });
        append_json_escaped(out, unique_key);
      }
      else if (QUILL_UNLIKELY(_append_json_escaped(out, key)))
      {
        // Repair can turn distinct byte strings into the same key, including keys already emitted.
        out.try_resize(args_offset);
        _append_repaired_json_named_args(out, named_args, is_field_key, unquoted_args);
        return;
      }

      _append_json_named_arg_value(out, named_arg.second, (unquoted & 1) != 0);
      unquoted >>= 1;
    }
  }

  /** Appends `prefix`, which ends with the key, and the MDC fields as a nested object */
  static void _append_json_mdc(fmtquill::memory_buffer& out, std::string_view prefix,
                               std::vector<std::pair<std::string, std::string>> const& mdc_fields)
  {
    append_to_buffer(out, prefix);
    size_t const first = out.size();
    _append_json_named_args(out, mdc_fields, [](std::string_view) { return false; });
    out[first] = '{'; // Replace the first field's leading comma.
    out.push_back('}');
  }

  /**
   * Appends `prefix`, which ends with the key and `[`, and the tags of the log statement, unless
   * `tags` is empty. Kept out of line, as most log statements have none
   */
  QUILL_NOINLINE static void _append_json_tags(fmtquill::memory_buffer& out,
                                               std::string_view prefix, std::string_view tags)
  {
    if (tags.empty())
    {
      return;
    }

    append_to_buffer(out, prefix);
    while (!tags.empty())
    {
      out.push_back('"');
      append_json_escaped(out, take_tag(tags));
      append_to_buffer(out, std::string_view{"\","});
    }
    out[out.size() - 1] = ']'; // Replace the last tag's trailing comma.
  }

  template <typename TIsTaken>
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD QUILL_NOINLINE static std::string _unique_named_arg_key(
    std::string_view key, TIsTaken const& is_taken)
  {
    std::string unique_key{key};

    for (size_t suffix{1};; ++suffix)
    {
      unique_key.resize(key.size());
      unique_key += '_';
      unique_key += std::to_string(suffix);

      if (!is_taken(unique_key))
      {
        return unique_key;
      }
    }
  }

  static void _append_json_named_arg_value(fmtquill::memory_buffer& out, std::string_view value,
                                           bool unquoted = false)
  {
    if (QUILL_UNLIKELY(unquoted))
    {
      _append_unquoted_json_named_arg_value(out, value);
      return;
    }

    append_to_buffer(out, std::string_view{"\":\""});
    append_json_escaped(out, value);
    append_to_buffer(out, std::string_view{"\""});
  }

  /** Kept out of line, so that the compiler still inlines the short copies of a quoted value */
  QUILL_NOINLINE static void _append_unquoted_json_named_arg_value(fmtquill::memory_buffer& out, std::string_view value)
  {
    append_to_buffer(out, std::string_view{"\":"});
    append_to_buffer(out, value);
  }

  template <typename TIsFieldKey>
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE static void _append_repaired_json_named_args(
    fmtquill::memory_buffer& out, std::vector<std::pair<std::string, std::string>> const& named_args,
    TIsFieldKey const& is_field_key, uint64_t unquoted_args)
  {
    std::vector<std::string> keys;
    keys.reserve(named_args.size());
    for (auto const& arg : named_args)
    {
      keys.push_back(_repaired_json_key(arg.first));
    }

    std::vector<std::string> emitted_keys;
    emitted_keys.reserve(keys.size());
    auto const was_emitted = [&emitted_keys](std::string_view key)
    { return std::find(emitted_keys.begin(), emitted_keys.end(), key) != emitted_keys.end(); };

    for (size_t i = 0; i < keys.size(); ++i)
    {
      std::string const& key = keys[i];
      if (is_field_key(key) || was_emitted(key))
      {
        emitted_keys.push_back(
          _unique_named_arg_key(key,
                                [&](std::string_view candidate)
                                {
                                  return is_field_key(candidate) || was_emitted(candidate) ||
                                    (std::find(keys.begin(), keys.end(), candidate) != keys.end());
                                }));
      }
      else
      {
        emitted_keys.push_back(key);
      }

      append_to_buffer(out, std::string_view{",\""});
      append_json_escaped(out, emitted_keys.back());
      _append_json_named_arg_value(out, named_args[i].second, (unquoted_args & 1) != 0);
      unquoted_args >>= 1;
    }
  }

  /** Repairs a key to plain UTF-8 for equality checks before JSON escaping. */
  static std::string _repaired_json_key(std::string_view key)
  {
    std::string repaired;
    repaired.reserve(key.size());

    for (size_t pos = 0; pos < key.size();)
    {
      size_t const byte_count = static_cast<unsigned char>(key[pos]) < 0x80
        ? 1
        : _utf8_sequence_size(key.data(), pos, key.size());
      if (byte_count == 0)
      {
        repaired += "\xEF\xBF\xBD";
        ++pos;
      }
      else
      {
        repaired.append(key.substr(pos, byte_count));
        pos += byte_count;
      }
    }
    return repaired;
  }

  /**
   * Appends `value` to `out` escaped for use inside a JSON string, e.g. a key or value written by
   * an overridden generate_json_message(). Quotes, backslashes and control characters are escaped,
   * and U+2028 and U+2029 as well. Valid UTF-8 is kept as it is, and each byte that is not part of
   * it, e.g. of Latin-1 text, is written as \uFFFD, the replacement character, so that the record
   * stays valid JSON.
   */
  static void append_json_escaped(fmtquill::memory_buffer& out, std::string_view value)
  {
    (void)_append_json_escaped(out, value);
  }

  /** @return true if the value contained malformed UTF-8. */
  static bool _append_json_escaped(fmtquill::memory_buffer& out, std::string_view value)
  {
    size_t const first = _find_json_escape_candidate(value.data(), 0, value.size());
    if (QUILL_LIKELY(first == value.size()))
    {
      append_to_buffer(out, value);
      return false;
    }

    return _append_json_escaped_from(out, value, first);
  }

private:
  /** Append the whole value, resuming the scan at the first escape or UTF-8 candidate. */
  QUILL_NOINLINE static bool _append_json_escaped_from(fmtquill::memory_buffer& out,
                                                       std::string_view value, size_t first)
  {
    // Pre-computed escape table for control characters (0x00..0x1F). Each entry is the 6-byte
    // \uXXXX form. Faster and locale-safe compared to per-byte snprintf.
    static constexpr char control_escape_table[32][7] = {
      "\\u0000", "\\u0001", "\\u0002", "\\u0003", "\\u0004", "\\u0005", "\\u0006", "\\u0007",
      "\\u0008", "\\u0009", "\\u000A", "\\u000B", "\\u000C", "\\u000D", "\\u000E", "\\u000F",
      "\\u0010", "\\u0011", "\\u0012", "\\u0013", "\\u0014", "\\u0015", "\\u0016", "\\u0017",
      "\\u0018", "\\u0019", "\\u001A", "\\u001B", "\\u001C", "\\u001D", "\\u001E", "\\u001F"};

    size_t const size = value.size();
    char const* const data = value.data();

    // Bytes that need no escape, nearly all of them, are appended in runs rather than one by one
    size_t run_begin = 0;
    bool repaired{false};

    for (size_t i = first; i < size; i = _find_json_escape_candidate(data, i, size))
    {
      unsigned char const c = static_cast<unsigned char>(data[i]);
      std::string_view escaped;
      size_t byte_count{1}; // The bytes of the character at `i`

      switch (c)
      {
      case '"':
        escaped = std::string_view{"\\\""};
        break;
      case '\\':
        escaped = std::string_view{"\\\\"};
        break;
      case '\b':
        escaped = std::string_view{"\\b"};
        break;
      case '\f':
        escaped = std::string_view{"\\f"};
        break;
      case '\n':
        escaped = std::string_view{"\\n"};
        break;
      case '\r':
        escaped = std::string_view{"\\r"};
        break;
      case '\t':
        escaped = std::string_view{"\\t"};
        break;
      default:
        if (c < 0x20)
        {
          escaped = std::string_view{control_escape_table[c], 6};
          break;
        }

        // A byte from 0x80 starts a UTF-8 sequence, which stays in the run when it is valid
        byte_count = _utf8_sequence_size(data, i, size);

        if (byte_count == 0)
        {
          escaped = std::string_view{"\\uFFFD"};
          byte_count = 1;
          repaired = true;
        }
        else if ((c == 0xE2) && (static_cast<unsigned char>(data[i + 1]) == 0x80) &&
                 ((static_cast<unsigned char>(data[i + 2]) == 0xA8) ||
                  (static_cast<unsigned char>(data[i + 2]) == 0xA9)))
        {
          // U+2028 (LINE SEPARATOR) and U+2029 (PARAGRAPH SEPARATOR) are valid JSON characters
          // but they break some JavaScript consumers that treat JSON as JS source
          escaped = (static_cast<unsigned char>(data[i + 2]) == 0xA8) ? std::string_view{"\\u2028"}
                                                                      : std::string_view{"\\u2029"};
        }
        break;
      }

      if (escaped.empty())
      {
        i += byte_count;
        continue;
      }

      append_to_buffer(out, std::string_view{data + run_begin, i - run_begin});
      append_to_buffer(out, escaped);

      i += byte_count;
      run_begin = i;
    }

    append_to_buffer(out, std::string_view{data + run_begin, size - run_begin});
    return repaired;
  }

protected:
  /**
   * @return the size of the valid UTF-8 sequence at `pos`, whose first byte is 0x80 or above, or 0
   * when it does not start one: a continuation byte, an overlong form, a surrogate, a code point
   * above U+10FFFF or a sequence cut short
   */
  QUILL_NODISCARD static size_t _utf8_sequence_size(char const* data, size_t pos, size_t size) noexcept
  {
    unsigned char const lead = static_cast<unsigned char>(data[pos]);

    // The range of the second byte, which excludes the overlong forms, the surrogates and the code
    // points above U+10FFFF, and of the bytes after it
    size_t sequence_size{0};
    unsigned char second_min{0x80};
    unsigned char second_max{0xBF};

    if ((lead >= 0xC2) && (lead <= 0xDF))
    {
      sequence_size = 2;
    }
    else if ((lead >= 0xE0) && (lead <= 0xEF))
    {
      sequence_size = 3;
      second_min = (lead == 0xE0) ? 0xA0 : 0x80;
      second_max = (lead == 0xED) ? 0x9F : 0xBF;
    }
    else if ((lead >= 0xF0) && (lead <= 0xF4))
    {
      sequence_size = 4;
      second_min = (lead == 0xF0) ? 0x90 : 0x80;
      second_max = (lead == 0xF4) ? 0x8F : 0xBF;
    }
    else
    {
      return 0;
    }

    if ((size - pos) < sequence_size)
    {
      return 0;
    }

    unsigned char const second = static_cast<unsigned char>(data[pos + 1]);
    if ((second < second_min) || (second > second_max))
    {
      return 0;
    }

    for (size_t i = 2; i < sequence_size; ++i)
    {
      if ((static_cast<unsigned char>(data[pos + i]) & 0xC0u) != 0x80u)
      {
        return 0;
      }
    }

    return sequence_size;
  }

  /**
   * Appends `value` in decimal, as std::to_chars() does. Splitting off 8 digits at a time shortens
   * the chain of divisions for the 19 digits of a timestamp in nanoseconds
   */
  static void _append_decimal(fmtquill::memory_buffer& out, uint64_t value)
  {
    constexpr uint64_t chunk_divisor{100'000'000};

    char digits[std::numeric_limits<uint64_t>::digits10 + 1u];
    char* const end = digits + sizeof(digits);
    char* begin = end;

    while (value >= chunk_divisor)
    {
      uint64_t const quotient = value / chunk_divisor;
      uint32_t const chunk = static_cast<uint32_t>(value - (quotient * chunk_divisor));
      value = quotient;

      // The digits of the two halves do not depend on each other
      uint32_t const high = chunk / 10'000u;
      uint32_t const low = chunk % 10'000u;

      begin -= 8;
      std::memcpy(begin, fmtquill::detail::digits2(high / 100u), 2);
      std::memcpy(begin + 2, fmtquill::detail::digits2(high % 100u), 2);
      std::memcpy(begin + 4, fmtquill::detail::digits2(low / 100u), 2);
      std::memcpy(begin + 6, fmtquill::detail::digits2(low % 100u), 2);
    }

    uint32_t remaining = static_cast<uint32_t>(value);

    while (remaining >= 100u)
    {
      begin -= 2;
      std::memcpy(begin, fmtquill::detail::digits2(remaining % 100u), 2);
      remaining /= 100u;
    }

    if (remaining >= 10u)
    {
      begin -= 2;
      std::memcpy(begin, fmtquill::detail::digits2(remaining), 2);
    }
    else
    {
      --begin;
      *begin = static_cast<char>('0' + remaining);
    }

    append_to_buffer(out, std::string_view{begin, static_cast<size_t>(end - begin)});
  }

  /** Appends `timestamp` as JsonSinkConfig::TimestampFormat::Rfc3339Utc */
  static void _append_rfc3339(fmtquill::memory_buffer& out, TimestampFormatter& formatter, uint64_t timestamp)
  {
    size_t const timestamp_size =
      formatter.prepare_timestamp(std::chrono::nanoseconds{static_cast<int64_t>(timestamp)});
    size_t const timestamp_offset = out.size();
    out.try_resize(timestamp_offset + timestamp_size);
    formatter.write_timestamp(out.data() + timestamp_offset);
    out.push_back('Z');
  }

  // Keep the protected scan helpers available to derived sinks.
  QUILL_NODISCARD static bool _has_json_escape_candidate(uint64_t word) noexcept
  {
    return has_json_escape_candidate(word);
  }

  QUILL_NODISCARD static size_t _find_json_escape_candidate(char const* data, size_t pos, size_t size) noexcept
  {
    return find_json_escape_candidate(data, pos, size);
  }

  fmtquill::memory_buffer _json_message;
  std::string _format;
  bool _json_message_ready{false};

private:
  /** RFC 3339 with nanoseconds, without the Z of UTC that follows it */
  static constexpr char const* _rfc3339_pattern{"%Y-%m-%dT%H:%M:%S.%Qns"};

  /** The layout of a JsonSinkConfig, see JsonLayout */
  class ConfiguredJsonLayout final : public JsonLayout
  {
  public:
    /**
     * @throws QuillError if two fields that the layout writes have the same key, or if the message
     * key is empty
     */
    explicit ConfiguredJsonLayout(JsonSinkConfig const& config)
      : _timestamp_format(config.timestamp_format()), _typed_values(config.typed_values())
    {
      // Every record has a message. A config that was moved from can have an empty key too
      if (config.message_key().empty())
      {
        QUILL_THROW(QuillError{"The message key of a JSON record cannot be empty"});
      }

      // `{"key":"` for the first field, `","key":"` for the others, and empty for a field left out
      auto const make_prefix = [this](std::string const& key)
      {
        if (key.empty())
        {
          return std::string{};
        }

        // Uniqueness is checked after repair, as a JSON reader sees the key.
        std::string repaired_key = _repaired_json_key(key);
        if (_is_field_key(repaired_key))
        {
          QUILL_THROW(QuillError{"Two fields of a JSON record have the key \"" + key + "\""});
        }

        fmtquill::memory_buffer prefix;
        append_to_buffer(prefix, _field_keys.empty() ? std::string_view{"{\""} : std::string_view{"\",\""});
        append_json_escaped(prefix, key);
        append_to_buffer(prefix, std::string_view{"\":\""});
        _field_keys.push_back(std::move(repaired_key));

        return std::string{prefix.data(), prefix.size()};
      };

      _timestamp_prefix = make_prefix(config.timestamp_key());
      _file_name_prefix = make_prefix(config.file_name_key());
      _line_prefix = make_prefix(config.line_key());
      _thread_id_prefix = make_prefix(config.thread_id_key());
      _logger_prefix = make_prefix(config.logger_key());
      _log_level_prefix = make_prefix(config.log_level_key());
      _message_prefix = make_prefix(config.message_key());
      _template_prefix = make_prefix(config.template_key());
      _mdc_prefix = make_prefix(config.mdc_key());
      if (!_mdc_prefix.empty())
      {
        _mdc_prefix.pop_back(); // The value is an object, so it has no opening quote.
      }

      _tags_prefix = make_prefix(config.tags_key());
      if (!_tags_prefix.empty())
      {
        _tags_prefix.erase(0, 1);  // The field before it already has its closing quote.
        _tags_prefix.back() = '['; // The value is an array.
      }

      for (size_t i = 0; i < _log_level_descriptions.size(); ++i)
      {
        fmtquill::memory_buffer description;
        append_json_escaped(description, config.log_level_description(static_cast<LogLevel>(i)));
        _log_level_descriptions[i].assign(description.data(), description.size());
      }
    }

    void append_fields(fmtquill::memory_buffer& json_message, LogRecord const& record,
                       std::string_view message_format) override
    {
      MacroMetadata const* const log_metadata = record.log_metadata;

      if (!_timestamp_prefix.empty())
      {
        append_to_buffer(json_message, _timestamp_prefix);
        _append_timestamp(json_message, record.log_timestamp);
      }

      _append_field(json_message, _file_name_prefix, log_metadata->file_name());
      _append_field(json_message, _line_prefix, log_metadata->line());
      _append_field(json_message, _thread_id_prefix, record.thread_id);
      _append_field(json_message, _logger_prefix, record.logger_name);

      if (!_log_level_prefix.empty())
      {
        append_to_buffer(json_message, _log_level_prefix);

        std::string const& log_level_description =
          _log_level_descriptions[static_cast<size_t>(record.log_level)];

        if (log_level_description.empty())
        {
          append_json_escaped(json_message, record.log_level_description);
        }
        else
        {
          append_to_buffer(json_message, log_level_description);
        }
      }

      _append_field(json_message, _message_prefix, record.log_message);

      if (record.named_args && !_template_prefix.empty())
      {
        append_to_buffer(json_message, _template_prefix);
        _append_json_message_format(json_message, *log_metadata, message_format);
      }

      if (!_mdc_prefix.empty() && record.mdc_fields && !record.mdc_fields->empty())
      {
        _append_json_mdc(json_message, _mdc_prefix, *record.mdc_fields);
      }
      else
      {
        json_message.push_back('"');
      }

      if (log_metadata->tags() && !_tags_prefix.empty())
      {
        _append_json_tags(json_message, _tags_prefix, log_metadata->tags());
      }

      if (record.named_args)
      {
        _append_json_named_args(
          json_message, *record.named_args, [this](std::string_view key)
          { return _is_field_key(key); }, _typed_values ? record.unquoted_named_args : 0);
      }
    }

  private:
    /** Appends `prefix` and `value`, unless the field is left out */
    static void _append_field(fmtquill::memory_buffer& json_message, std::string const& prefix, std::string_view value)
    {
      if (!prefix.empty())
      {
        append_to_buffer(json_message, prefix);
        append_json_escaped(json_message, value);
      }
    }

    void _append_timestamp(fmtquill::memory_buffer& json_message, uint64_t timestamp)
    {
      if (_timestamp_format == JsonSinkConfig::TimestampFormat::EpochNanoseconds)
      {
        _append_decimal(json_message, timestamp);
      }
      else
      {
        _append_rfc3339(json_message, _timestamp_formatter, timestamp);
      }
    }

    /** @return true for the key of a field that the layout writes */
    QUILL_NODISCARD bool _is_field_key(std::string_view key) const noexcept
    {
      return std::find(_field_keys.begin(), _field_keys.end(), key) != _field_keys.end();
    }

    std::string _timestamp_prefix;
    std::string _file_name_prefix;
    std::string _line_prefix;
    std::string _thread_id_prefix;
    std::string _logger_prefix;
    std::string _log_level_prefix;
    std::string _message_prefix;
    std::string _template_prefix;
    std::string _mdc_prefix;
    std::string _tags_prefix;

    /** Escaped, or empty for the description of the backend */
    std::array<std::string, LogLevelCount> _log_level_descriptions;

    /** The keys that the layout writes, as they are configured */
    std::vector<std::string> _field_keys;

    TimestampFormatter _timestamp_formatter{_rfc3339_pattern, Timezone::GmtTime};
    JsonSinkConfig::TimestampFormat _timestamp_format;
    bool _typed_values;
  };

  /** Appends the fields of the record, in the layout of the JsonSinkConfig of the sink if it has one */
  QUILL_ATTRIBUTE_HOT void _append_json_fields(LogRecord const& record, char const* message_format)
  {
    if (QUILL_UNLIKELY(static_cast<bool>(_json_layout)))
    {
      _json_layout->append_fields(_json_message, record,
                                  _message_format_view(*record.log_metadata, message_format));
    }
    else
    {
      generate_json_message(record, message_format);
    }
  }

  /** Set by _set_json_sink_config() */
  std::unique_ptr<JsonLayout> _json_layout;

  /** The timestamp of generate_json_message() */
  TimestampFormatter _timestamp_formatter{_rfc3339_pattern, Timezone::GmtTime};
};
} // namespace detail

QUILL_END_EXPORT

/**
 * JSON File Sink
 */
QUILL_BEGIN_EXPORT
class JsonFileSink : public detail::JsonSink<FileSink>
{
public:
  JsonFileSink(fs::path const& filename, FileSinkConfig const& config,
               FileEventNotifier file_event_notifier = FileEventNotifier{}, bool do_fopen = true,
               std::chrono::system_clock::time_point start_time = std::chrono::system_clock::now())
    : detail::JsonSink<FileSink>(filename, config, std::move(file_event_notifier), do_fopen, start_time)
  {
  }

  /**
   * Writes the records with the keys, the log level names and the timestamp of `json_config`. The
   * other parameters are the ones of the constructor above. It is a template only so that `{}` as
   * the third argument still is the FileEventNotifier of the constructor above.
   * @throws QuillError if two fields that the sink writes have the same key, or if the message key
   * is empty, before the file is opened
   */
  template <typename TJsonSinkConfig, typename = std::enable_if_t<std::is_same_v<TJsonSinkConfig, JsonSinkConfig>>>
  JsonFileSink(fs::path const& filename, FileSinkConfig const& config, TJsonSinkConfig const& json_config,
               FileEventNotifier file_event_notifier = FileEventNotifier{}, bool do_fopen = true,
               std::chrono::system_clock::time_point start_time = std::chrono::system_clock::now())
    : JsonFileSink(filename, config, std::move(file_event_notifier), false, start_time)
  {
    // Before the file is opened, so that a config that throws does not truncate it in open mode 'w'
    _set_json_sink_config(json_config);

    if (do_fopen && _opens_file())
    {
      open_file(_filename, _config.open_mode());
    }
  }

  ~JsonFileSink() override = default;

protected:
  /** Binary records are ignored, so they contribute no bytes to size rotation. */
  QUILL_NODISCARD constexpr size_t binary_write_size(BinaryRecord const&) const noexcept
  {
    return 0;
  }
};

/**
 * JSON Console Sink
 */
class JsonConsoleSink : public detail::JsonSink<StreamSink>
{
public:
  /** Writes the records to stdout */
  JsonConsoleSink() : JsonConsoleSink("stdout") {}

  /**
   * @param stream "stdout" or "stderr", e.g. for a program that writes its results to stdout
   * @throws QuillError if the stream has another name
   */
  explicit JsonConsoleSink(std::string const& stream)
    : detail::JsonSink<StreamSink>(detail::validated_console_stream(stream), nullptr)
  {
  }

  /**
   * Writes the records with the keys, the log level names and the timestamp of `json_config`
   * @throws QuillError if two fields that the sink writes have the same key, if the message key is
   * empty, or if the stream is not "stdout" or "stderr"
   */
  explicit JsonConsoleSink(JsonSinkConfig const& json_config, std::string const& stream = "stdout")
    : JsonConsoleSink(stream)
  {
    _set_json_sink_config(json_config);
  }

  ~JsonConsoleSink() override = default;
};
QUILL_END_EXPORT

QUILL_END_NAMESPACE
