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
#include "quill/core/MacroMetadata.h"           // IWYU pragma: export
#include "quill/core/PatternFormatterOptions.h" // IWYU pragma: export
#include "quill/core/QuillError.h"              // IWYU pragma: export
#include "quill/sinks/LogRecord.h"              // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <array>
  #include <bitset>
  #include <chrono>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <limits>
  #include <string>
  #include <string_view>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

class PatternFormatter
{
  /** Public classes **/
public:
  enum Attribute : uint8_t
  {
    Time = 0,
    FileName,
    CallerFunction,
    LogLevel,
    LogLevelShortCode,
    LineNumber,
    Logger,
    FullPath,
    ThreadId,
    ThreadName,
    ProcessId,
    SourceLocation,
    ShortSourceLocation,
    Message,
    Mdc,
    Tags,
    NamedArgs,
    ATTR_NR_ITEMS
  };

  /** Main PatternFormatter class **/
public:
  /**
   * Constructor for a PatternFormatter with custom formatting options.
   *
   * @param options The PatternFormatterOptions object containing the formatting configuration.
   *                @see PatternFormatterOptions for detailed information on available options.
   *
   * @throws QuillError if the format string in options is invalid
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE explicit PatternFormatter(PatternFormatterOptions options)
    : _options(std::move(options)),
      _timestamp_formatter(_options.timestamp_pattern, _options.timestamp_timezone)
  {
    _set_pattern();
    _message_with_newline = (_options.format_pattern == "%(message)") && (_options.pattern_suffix == '\n');
  }

  /***/
  PatternFormatter(PatternFormatter const& other) = delete;
  PatternFormatter& operator=(PatternFormatter const& other) = delete;

  /***/
  PatternFormatter& operator=(PatternFormatter&& other) noexcept = default;
  PatternFormatter(PatternFormatter&& other) noexcept = default;

  /***/
  ~PatternFormatter() = default;

  /**
   * Formats a log record with this pattern. The record's log_statement is not used.
   * A pattern with an attribute of the log statement, i.e. %(file_name), %(caller_function),
   * %(line_number), %(full_path), %(source_location), %(short_source_location) or %(tags), needs
   * the record's log_metadata.
   * @return the formatted statement, valid until the next call
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT std::string_view format(LogRecord const& record)
  {
    if (_options.format_pattern.empty())
    {
      // No formatting is needed when the format pattern is empty.
      // For example, in JsonFileSink, we can retrieve the MacroMetadata and the named arguments as
      // key-value pairs, but we do not need to format the log statement.
      return std::string_view{};
    }

    // clear out the existing buffer
    _formatted_log_message_buffer.clear();

    std::string_view log_msg = record.log_message;
    // A pattern of %(message) alone, e.g. of CsvWriter, is the message and a new line
    if (_message_with_newline)
    {
      return _format_message_with_newline(log_msg);
    }

    // Repeat the metadata on every line unless that would also repeat the named arguments.
    if (_options.add_metadata_to_multi_line_logs &&
        (!record.named_args || record.named_args->empty() || !_is_set_in_pattern[Attribute::NamedArgs]))
    {
      for (size_t end = log_msg.find('\n'); end != std::string_view::npos; end = log_msg.find('\n'))
      {
        auto const formatted = _format_line(record, log_msg.substr(0, end + 1));
        log_msg.remove_prefix(end + 1);
        if (log_msg.empty())
        {
          return formatted;
        }
      }
    }
    else if (!log_msg.empty() && log_msg.back() == '\n')
    {
      return _format_line(record, log_msg);
    }

    // A single message (even an empty one), or the last line without a newline.
    return _format(record, log_msg);
  }

  /** Out of line, so that format() stays small enough to inline into its caller */
  QUILL_NOINLINE std::string_view _format_message_with_newline(std::string_view log_msg)
  {
    detail::append_to_buffer(_formatted_log_message_buffer, log_msg);
    if (log_msg.empty() || log_msg.back() != '\n')
    {
      _formatted_log_message_buffer.push_back('\n');
    }
    return {_formatted_log_message_buffer.data(), _formatted_log_message_buffer.size()};
  }

  /**
   * Formats a log statement from its individual fields, see format(LogRecord const&).
   * @return the formatted statement, valid until the next call
   */
  QUILL_NODISCARD std::string_view format(uint64_t timestamp, std::string_view thread_id,
                                          std::string_view thread_name, std::string_view process_id,
                                          std::string_view logger_name, std::string_view log_level_description,
                                          std::string_view log_level_short_code,
                                          MacroMetadata const& log_statement_metadata,
                                          std::vector<std::pair<std::string, std::string>> const* named_args,
                                          std::string_view log_msg, std::string_view mdc)
  {
    LogRecord record;
    record.log_metadata = &log_statement_metadata;
    record.log_timestamp = timestamp;
    record.thread_id = thread_id;
    record.thread_name = thread_name;
    record.process_id = process_id;
    record.logger_name = logger_name;
    record.log_level = log_statement_metadata.log_level();
    record.log_level_description = log_level_description;
    record.log_level_short_code = log_level_short_code;
    record.named_args = named_args;
    record.log_message = log_msg;
    record.mdc = mdc;
    return format(record);
  }

  /***/
  QUILL_NODISCARD PatternFormatterOptions const& get_options() const noexcept { return _options; }

  /**
   * @return empty, or a warning that the timestamp pattern is formatted with strftime() on every
   * call because it contains a time-of-day specifier that cannot be cached, e.g. `%-H`
   */
  QUILL_NODISCARD std::string const& timestamp_pattern_warning() const noexcept
  {
    return _timestamp_formatter.warning();
  }

protected:
  /***/
  QUILL_NODISCARD static std::string_view _process_source_location_path(std::string_view source_location,
                                                                        std::string const& strip_prefix,
                                                                        bool remove_relative_paths)
  {
    std::string_view result = source_location;

    // First, handle removal of relative paths if requested
    if (remove_relative_paths)
    {
      // Remove any relative paths (e.g., relative paths can appear when using a mounted volume under docker)

      size_t const forward_slash_pos = _find_last(result, "../");
      size_t const backslash_pos = _find_last(result, "..\\");
      size_t relative_path_pos{forward_slash_pos};

      bool const use_backslash_pos = (backslash_pos != std::string_view::npos) &&
        ((relative_path_pos == std::string_view::npos) || (backslash_pos > relative_path_pos));
      if (use_backslash_pos)
      {
        relative_path_pos = backslash_pos;
      }

      if (relative_path_pos != std::string_view::npos)
      {
        result = result.substr(relative_path_pos + 3u);
      }
    }

    // Then handle prefix stripping
    if (!strip_prefix.empty())
    {
      // Find the last occurrence of the prefix in the path
      size_t prefix_pos = _find_last(result, strip_prefix);

      if (prefix_pos != std::string_view::npos)
      {
        size_t after_prefix_pos = prefix_pos + strip_prefix.size();

        // If the prefix doesn't end with a separator and there is a character after the prefix
        // and that character is a separator, skip it as well
        if (after_prefix_pos < result.length() &&
            ((result[after_prefix_pos] == '/') || (result[after_prefix_pos] == '\\')))
        {
          after_prefix_pos++;
        }

        return result.substr(after_prefix_pos);
      }
      // Prefix not found, use the full path
    }

    // No prefix set or prefix not found, use the full path
    return result;
  }

private:
  /**
   * Keep CRLF together after any trailing metadata. The line includes the LF.
   * Keep this out of line so the common single-line path in format() stays small.
   */
  QUILL_NOINLINE std::string_view _format_line(LogRecord const& record, std::string_view line)
  {
    if (_options.pattern_suffix != '\n')
    {
      return _format(record, line);
    }

    line.remove_suffix(1);
    if (line.empty() || line.back() != '\r')
    {
      return _format(record, line);
    }

    line.remove_suffix(1);
    (void)_format(record, line);
    _formatted_log_message_buffer[_formatted_log_message_buffer.size() - 1] = '\r';
    _formatted_log_message_buffer.push_back('\n');
    return {_formatted_log_message_buffer.data(), _formatted_log_message_buffer.size()};
  }

  /**
   * @return the position of the last occurrence of `token` in `text`, or npos. Like rfind(), but
   * the forward search skips to each occurrence of the first character of `token`, while rfind()
   * compares the whole token at every position of a source path
   */
  QUILL_NODISCARD static size_t _find_last(std::string_view text, std::string_view token) noexcept
  {
    size_t last_pos{std::string_view::npos};

    for (size_t pos = text.find(token); pos != std::string_view::npos; pos = text.find(token, pos + 1))
    {
      last_pos = pos;
    }

    return last_pos;
  }

  /** How _format() writes the value of a part */
  enum class PartKind : uint8_t
  {
    Value,          /**< Copied */
    Timestamp,      /**< Written by TimestampFormatter::write_timestamp() */
    PaddedValue,    /**< The specs only pad it to a width, which _format() does for ASCII values */
    TruncatedValue, /**< The specs only truncate it to a precision and pad it, done as above */
    FormattedValue, /**< Written by fmt with its specs */
  };

  /** A pre-parsed attribute and the literal text immediately preceding it. */
  struct FormatPart
  {
    size_t literal_pos{0};
    size_t literal_size{0};
    Attribute attribute{Attribute::ATTR_NR_ITEMS};
    fmtquill::format_specs specs;
    PartKind kind{PartKind::Value};
  };

  /** _write_padded() fills a field up to this width with stores of a fixed size */
  static constexpr size_t fixed_fill_size{32};

  /** _write_literal() copies a literal up to this size with a copy of this fixed size */
  static constexpr size_t literal_copy_size{16};

  /** Attribute names, at the same index as the Attribute enum **/
  static constexpr std::array<std::string_view, Attribute::ATTR_NR_ITEMS> _attribute_names{
    "time",
    "file_name",
    "caller_function",
    "log_level",
    "log_level_short_code",
    "line_number",
    "logger",
    "full_path",
    "thread_id",
    "thread_name",
    "process_id",
    "source_location",
    "short_source_location",
    "message",
    "mdc",
    "tags",
    "named_args"};

  /**
   * Splits the pattern into literal text and %(attribute[:format_spec]) parts.
   * e.g. "%(time) [%(thread_id)] %(log_level:<12) - " becomes
   *   {"", Time}, {" [", ThreadId}, {"] ", LogLevel, "<12"} and the trailing literal " - "
   */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _set_pattern()
  {
    std::string pattern = _options.format_pattern;

    if (_options.pattern_suffix != PatternFormatterOptions::NO_SUFFIX)
    {
      // Use a literal line terminator here, such as '\n'.
      pattern += _options.pattern_suffix;
    }

    size_t literal_begin = 0;
    size_t pos = 0;

    while (pos < pattern.size())
    {
      char const c = pattern[pos];
      bool const has_next = (pos + 1u) < pattern.size();

      if ((c == '{') || (c == '}'))
      {
        // Literal braces can be written directly; the doubled fmt spelling yields one brace
        _literal_buffer += c;
        pos += (has_next && (pattern[pos + 1u] == c)) ? 2u : 1u;
        continue;
      }

      if ((c != '%') || !has_next || (pattern[pos + 1u] != '('))
      {
        _literal_buffer += c;
        ++pos;
        continue;
      }

      size_t const closed_paren_pos = pattern.find(')', pos + 2u);

      if (closed_paren_pos == std::string::npos)
      {
        QUILL_THROW(QuillError{"Invalid format pattern, a ')' is missing in \"" + _options.format_pattern + "\""});
      }

      std::string_view const attr{pattern.data() + pos + 2u, closed_paren_pos - (pos + 2u)};
      size_t const colon_pos = attr.find(':');
      std::string_view const attr_name = attr.substr(0, colon_pos);

      size_t attr_index = 0;
      while ((attr_index < _attribute_names.size()) && (_attribute_names[attr_index] != attr_name))
      {
        ++attr_index;
      }

      if (attr_index == _attribute_names.size())
      {
        QUILL_THROW(QuillError{"Invalid format pattern, attribute with name \"" +
                               std::string{attr_name} + "\" is invalid"});
      }

      if (_is_set_in_pattern.test(attr_index))
      {
        QUILL_THROW(QuillError{"Invalid format pattern, attribute with name \"" +
                               std::string{attr_name} + "\" is used more than once"});
      }

      _is_set_in_pattern.set(attr_index);

      FormatPart part{
        literal_begin, _literal_buffer.size() - literal_begin, static_cast<Attribute>(attr_index), {}, PartKind::Value};

      if (colon_pos != std::string_view::npos)
      {
        part.specs = _parse_format_specs(attr.substr(colon_pos + 1u));
        part.kind = !_is_padding_only(part.specs) ? PartKind::FormattedValue
          : (part.specs.precision >= 0)           ? PartKind::TruncatedValue
                                                  : PartKind::PaddedValue;
        _fixed_room += _padding_room(part);
        _has_values_not_copied = _has_values_not_copied || (part.kind != PartKind::PaddedValue);
      }
      else if (part.attribute == Attribute::Time)
      {
        // Written straight into the statement, see _format()
        part.kind = PartKind::Timestamp;
        _is_timestamp_written_in_place = true;
      }

      _format_parts.push_back(part);
      literal_begin = _literal_buffer.size();
      pos = closed_paren_pos + 1u;
    }

    // The fields in the default pattern are prepared in _format(). Check once if
    // this pattern needs any of the others too.
    auto other_attributes = _is_set_in_pattern;
    other_attributes.reset(Time).reset(LogLevel).reset(Logger).reset(ThreadId);
    other_attributes.reset(ShortSourceLocation).reset(Mdc).reset(Message);
    _has_other_attributes = other_attributes.any();

    _take_out_leading_and_trailing_parts();

    _trailing_literal_pos = literal_begin;
    _trailing_literal_size = _literal_buffer.size() - literal_begin;

    // The room that a statement takes beyond its values, see _format()
    _fixed_room += _literal_buffer.size() + literal_copy_size;

    // A copy of literal_copy_size from the start of any literal stays in the string
    _literal_buffer.append(literal_copy_size, '\0');
  }

  /**
   * A pattern usually starts with %(time) and often ends with %(message). Without format specs,
   * and with no literal before the timestamp, they are written before and after the parts, which
   * then leave fewer parts to go through for each statement
   */
  QUILL_ATTRIBUTE_COLD void _take_out_leading_and_trailing_parts()
  {
    if (!_format_parts.empty() && _format_parts.front().kind == PartKind::Timestamp &&
        _format_parts.front().literal_size == 0)
    {
      _starts_with_timestamp = true;
      _format_parts.erase(_format_parts.begin());
    }

    // The default pattern ends with %(message)%(mdc), and the MDC is usually empty
    size_t const parts_count = _format_parts.size();
    if ((parts_count >= 2) && (_format_parts.back().attribute == Attribute::Mdc) &&
        (_format_parts.back().kind == PartKind::Value) && (_format_parts.back().literal_size == 0) &&
        (_format_parts[parts_count - 2].attribute == Attribute::Message) &&
        (_format_parts[parts_count - 2].kind == PartKind::Value))
    {
      _ends_with_mdc = true;
      _format_parts.pop_back();
    }

    if (!_format_parts.empty() && _format_parts.back().attribute == Attribute::Message &&
        _format_parts.back().kind == PartKind::Value)
    {
      // Its literal is right before the trailing literal in _literal_buffer
      _message_literal_size = _format_parts.back().literal_size;
      _ends_with_message = true;
      _format_parts.pop_back();
    }
  }

  /***/
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD QUILL_NOINLINE static fmtquill::format_specs _parse_format_specs(std::string_view spec)
  {
    fmtquill::detail::dynamic_format_specs<char> specs;

    auto const parse = [&specs, spec]()
    {
      fmtquill::parse_context<char> parse_context{fmtquill::string_view{spec.data(), spec.size()}};
      char const* const end = spec.data() + spec.size();
      char const* const parsed_end = fmtquill::detail::parse_format_specs(
        spec.data(), end, specs, parse_context, fmtquill::detail::type::string_type);

      if (parsed_end != end)
      {
        fmtquill::report_error("invalid format specifier");
      }

      if (specs.dynamic())
      {
        fmtquill::report_error("width/precision is not integer");
      }
    };

#if defined(QUILL_NO_EXCEPTIONS)
    parse();
#else
    try
    {
      parse();
    }
    catch (fmtquill::format_error const& error)
    {
      QUILL_THROW(QuillError{"Invalid format pattern: " + std::string{error.what()}});
    }
#endif

    return specs;
  }

  /**
   * @return true if `specs` only set a width and an optional precision, with an optional
   * single-byte fill and an alignment. fmt truncates and pads a string by its display width, which
   * it measures by decoding every code point. The display width of ASCII text is its length, so
   * _format() truncates and pads ASCII values itself.
   */
  QUILL_NODISCARD static bool _is_padding_only(fmtquill::format_specs const& specs) noexcept
  {
    return (specs.width > 0) && (specs.dynamic_width() == fmtquill::arg_id_kind::none) &&
      (specs.dynamic_precision() == fmtquill::arg_id_kind::none) &&
      ((specs.type() == fmtquill::presentation_type::none) ||
       (specs.type() == fmtquill::presentation_type::string)) &&
      (specs.sign() == fmtquill::sign::none) && !specs.alt() && !specs.localized() &&
      (specs.fill_size() == 1) && (specs.align() != fmtquill::align::numeric);
  }

  /**
   * Writes `value` formatted with `specs`. fmt truncates a string to the precision by its display
   * width, which it measures by decoding every code point. ASCII text is one column per byte, so an
   * ASCII value is truncated here and fmt only pads it. Out of line, like the fmt call it replaces,
   * so that the common path of _format() is unchanged.
   */
  QUILL_NOINLINE static void _write_formatted(fmtquill::appender out, std::string_view value,
                                              fmtquill::format_specs const& specs)
  {
    if ((specs.precision >= 0) && (specs.type() != fmtquill::presentation_type::debug))
    {
      std::string_view const truncated_value = _truncated(value, specs);

      if (detail::is_ascii(truncated_value))
      {
        (void)fmtquill::detail::write_bytes<char>(
          out, fmtquill::string_view{truncated_value.data(), truncated_value.size()}, specs);
        return;
      }
    }

    (void)fmtquill::detail::write<char>(out, fmtquill::string_view{value.data(), value.size()}, specs);
  }

  /** @return `value` truncated to the precision that `specs` set, its display width when it is ASCII */
  QUILL_NODISCARD static std::string_view _truncated(std::string_view value,
                                                     fmtquill::format_specs const& specs) noexcept
  {
    return value.substr(0, static_cast<size_t>(specs.precision));
  }

  /**
   * Writes an ASCII `value` padded as fmt pads a string: aligned left unless specified. `dest` has
   * room for the value and _padding_room() bytes more
   * @return the end of the field
   */
  static char* _write_padded(char* dest, std::string_view value, fmtquill::format_specs const& specs) noexcept
  {
    auto const width = static_cast<size_t>(specs.width);

    if (width <= value.size())
    {
      return detail::copy_bytes(dest, value.data(), value.size());
    }

    size_t const padding = width - value.size();
    size_t const left_padding = (specs.align() == fmtquill::align::right) ? padding
      : (specs.align() == fmtquill::align::center)                        ? padding / 2
                                                                          : 0;

    // The whole field is filled and the value is copied over it. A fill of a fixed size, which
    // can write past the field, is a few stores instead of a call to memset
    if (width <= fixed_fill_size)
    {
      std::memset(dest, specs.fill_unit<char>(), fixed_fill_size);
    }
    else
    {
      std::memset(dest, specs.fill_unit<char>(), width);
    }

    (void)detail::copy_bytes(dest + left_padding, value.data(), value.size());
    return dest + width;
  }

  /**
   * Writes an ASCII `value` truncated to the precision and padded. Out of line, so that _format()
   * does not hold a second copy of _write_padded()
   * @return the end of the field
   */
  QUILL_NOINLINE static char* _write_truncated(char* dest, std::string_view value,
                                               fmtquill::format_specs const& specs) noexcept
  {
    return _write_padded(dest, _truncated(value, specs), specs);
  }

  /** @return the most bytes that _write_padded() writes in addition to the value of `part` */
  QUILL_NODISCARD static size_t _padding_room(FormatPart const& part) noexcept
  {
    if ((part.kind != PartKind::PaddedValue) && (part.kind != PartKind::TruncatedValue))
    {
      return 0;
    }

    auto const width = static_cast<size_t>(part.specs.width);
    return (width > fixed_fill_size) ? width : fixed_fill_size;
  }

  /**
   * Makes room for `size` bytes after the formatted statement. The size is 64-bit, as the room of
   * the widest fields does not fit a 32-bit size_t
   * @return the end of the formatted statement, where its next piece is written
   */
  char* _reserve_formatted_log_message(uint64_t size)
  {
    size_t const used = _formatted_log_message_buffer.size();

    if (QUILL_UNLIKELY(static_cast<uint64_t>(_formatted_log_message_buffer.capacity() - used) < size))
    {
      if (size > static_cast<uint64_t>((std::numeric_limits<size_t>::max)() - used))
      {
        QUILL_THROW(QuillError{"The formatted log statement is larger than the address space"});
      }

      _formatted_log_message_buffer.try_reserve(used + static_cast<size_t>(size));
    }

    return _formatted_log_message_buffer.data() + used;
  }

  /** @return the sum of the sizes of the values that fmt writes and of the bytes a precision cuts off */
  QUILL_NODISCARD uint64_t _size_of_values_not_copied() const noexcept
  {
    uint64_t size{0};

    for (FormatPart const& part : _format_parts)
    {
      std::string_view const value = _attribute_values[part.attribute];

      if (part.kind == PartKind::FormattedValue)
      {
        size += value.size();
      }
      else if (part.kind == PartKind::TruncatedValue)
      {
        size += value.size() - _truncated(value, part.specs).size();
      }
    }

    return size;
  }

  /**
   * @return the room that the parts from `part` on and the trailing literal take, see _format()
   */
  QUILL_NODISCARD uint64_t _room_from(FormatPart const* part) const noexcept
  {
    uint64_t room{_trailing_literal_size + literal_copy_size};

    for (FormatPart const* const end = _format_parts.data() + _format_parts.size(); part != end; ++part)
    {
      room += part->literal_size + _padding_room(*part);

      if (part->kind == PartKind::Timestamp)
      {
        room += _timestamp_formatter.prepared_size();
      }
      else if (part->kind == PartKind::TruncatedValue)
      {
        room += _truncated(_attribute_values[part->attribute], part->specs).size();
      }
      else if (part->kind != PartKind::FormattedValue)
      {
        room += _attribute_values[part->attribute].size();
      }
    }

    return room;
  }

  /**
   * @return the size of the value, which is added to the room the statement takes
   */
  template <size_t Index, typename T>
  size_t _set_arg_val(T const& arg)
  {
    _attribute_values[Index] = arg;
    return _attribute_values[Index].size();
  }

  /**
   * Copies a literal of the pattern. A short literal is copied with one move of a fixed size, which
   * reads into the padding at the end of _literal_buffer and writes into the room of the statement
   * @return the end of the literal in `dest`
   */
  static char* _write_literal(char* dest, char const* literal, size_t literal_size) noexcept
  {
    if (literal_size <= literal_copy_size)
    {
      std::memcpy(dest, literal, literal_copy_size);
    }
    else
    {
      std::memcpy(dest, literal, literal_size);
    }

    return dest + literal_size;
  }

  /**
   * Formats the named arguments as "name: value, name: value". Out of line so that its appends do
   * not stop the compiler from inlining the ones in _format()
   */
  QUILL_NOINLINE std::string_view _format_named_args(std::vector<std::pair<std::string, std::string>> const* named_args)
  {
    _formatted_named_args_buffer.clear();

    if (named_args)
    {
      for (size_t i = 0; i < named_args->size(); ++i)
      {
        detail::append_to_buffer(_formatted_named_args_buffer, (*named_args)[i].first);
        detail::append_to_buffer(_formatted_named_args_buffer, std::string_view{": "});
        detail::append_to_buffer(_formatted_named_args_buffer, (*named_args)[i].second);

        if (i != named_args->size() - 1)
        {
          detail::append_to_buffer(_formatted_named_args_buffer, std::string_view{", "});
        }
      }
    }

    return std::string_view{_formatted_named_args_buffer.data(), _formatted_named_args_buffer.size()};
  }

  /***/
  QUILL_NOINLINE uint64_t _prepare_other_attributes(LogRecord const& record)
  {
    MacroMetadata const* const log_statement_metadata = record.log_metadata;
    uint64_t values_size{0};

    if (_is_set_in_pattern[Attribute::FileName])
    {
      values_size += _set_arg_val<Attribute::FileName>(log_statement_metadata->file_name());
    }

    if (_is_set_in_pattern[Attribute::CallerFunction])
    {
      std::string_view const function_name = _options.process_function_name
        ? _options.process_function_name(log_statement_metadata->caller_function())
        : std::string_view{log_statement_metadata->caller_function()};

      values_size += _set_arg_val<Attribute::CallerFunction>(function_name);
    }

    if (_is_set_in_pattern[Attribute::LogLevelShortCode])
    {
      values_size += _set_arg_val<Attribute::LogLevelShortCode>(record.log_level_short_code);
    }

    if (_is_set_in_pattern[Attribute::LineNumber])
    {
      values_size += _set_arg_val<Attribute::LineNumber>(log_statement_metadata->line());
    }

    if (_is_set_in_pattern[Attribute::FullPath])
    {
      values_size += _set_arg_val<Attribute::FullPath>(log_statement_metadata->full_path());
    }

    if (_is_set_in_pattern[Attribute::ThreadName])
    {
      values_size += _set_arg_val<Attribute::ThreadName>(record.thread_name);
    }

    if (_is_set_in_pattern[Attribute::ProcessId])
    {
      values_size += _set_arg_val<Attribute::ProcessId>(record.process_id);
    }

    if (_is_set_in_pattern[Attribute::SourceLocation])
    {
      values_size += _set_arg_val<Attribute::SourceLocation>(_process_source_location_path(
        log_statement_metadata->source_location(), _options.source_location_path_strip_prefix,
        _options.source_location_remove_relative_paths));
    }

    if (_is_set_in_pattern[Attribute::NamedArgs])
    {
      values_size += _set_arg_val<Attribute::NamedArgs>(_format_named_args(record.named_args));
    }

    if (_is_set_in_pattern[Attribute::Tags])
    {
      std::string_view tags{};

      if (log_statement_metadata->tags())
      {
        if (_options.process_tags)
        {
          _processed_tags = _options.process_tags(log_statement_metadata->tags());
          tags = _processed_tags;
        }
        else
        {
          tags = log_statement_metadata->tags();
        }
      }

      values_size += _set_arg_val<Attribute::Tags>(tags);
    }

    return values_size;
  }

  QUILL_ATTRIBUTE_HOT std::string_view _format(LogRecord const& record, std::string_view log_msg)
  {
    // Only the attributes of the log statement read it, so a record built outside the backend
    // without metadata can be formatted with a pattern that does not use them
    MacroMetadata const* const log_statement_metadata = record.log_metadata;

    // The sum of the sizes of the values, for the room that the statement takes
    uint64_t values_size{0};

    if (_is_set_in_pattern[Attribute::Time])
    {
      // A timestamp without format specs is written straight into the statement, while it is
      // formatted on its own for the specs
      std::chrono::nanoseconds const timestamp{record.log_timestamp};
      values_size += _is_timestamp_written_in_place
        ? _timestamp_formatter.prepare_timestamp(timestamp)
        : _set_arg_val<Attribute::Time>(_timestamp_formatter.format_timestamp(timestamp));
    }

    if (_is_set_in_pattern[Attribute::LogLevel])
    {
      values_size += _set_arg_val<Attribute::LogLevel>(record.log_level_description);
    }

    if (_is_set_in_pattern[Attribute::Logger])
    {
      values_size += _set_arg_val<Attribute::Logger>(record.logger_name);
    }

    if (_is_set_in_pattern[Attribute::ThreadId])
    {
      values_size += _set_arg_val<Attribute::ThreadId>(record.thread_id);
    }

    if (_is_set_in_pattern[Attribute::ShortSourceLocation])
    {
      values_size +=
        _set_arg_val<Attribute::ShortSourceLocation>(log_statement_metadata->short_source_location());
    }

    if (_is_set_in_pattern[Attribute::Mdc])
    {
      values_size += _set_arg_val<Attribute::Mdc>(record.mdc);
    }

    if (_has_other_attributes)
    {
      values_size += _prepare_other_attributes(record);
    }

    if (_ends_with_message)
    {
      values_size += log_msg.size();
    }
    else if (_is_set_in_pattern[Attribute::Message])
    {
      values_size += _set_arg_val<Attribute::Message>(log_msg);
    }

    // A value that fmt writes because of its format specs takes no room here, and a value truncated
    // to a precision only the room of what is left of it
    if (QUILL_UNLIKELY(_has_values_not_copied))
    {
      values_size -= _size_of_values_not_copied();
    }

    // The room for the whole statement is reserved once, and the pieces are written at a local
    // position. Appending each piece to the buffer checks the capacity, stores the size and loads
    // it back for the next one, as a write through a char* can change the buffer's fields
    char* out = _reserve_formatted_log_message(values_size + _fixed_room);

    if (_starts_with_timestamp)
    {
      out = _timestamp_formatter.write_timestamp(out);
    }

    for (FormatPart const& part : _format_parts)
    {
      out = _write_literal(out, _literal_buffer.data() + part.literal_pos, part.literal_size);
      std::string_view const value = _attribute_values[part.attribute];

      if (part.kind == PartKind::Value)
      {
        // All pattern attributes are string views, so the common case needs no fmt dispatch.
        out = detail::copy_bytes(out, value.data(), value.size());
      }
      else if (part.kind == PartKind::Timestamp)
      {
        out = _timestamp_formatter.write_timestamp(out);
      }
      else if ((part.kind == PartKind::PaddedValue) && detail::is_ascii(value))
      {
        out = _write_padded(out, value, part.specs);
      }
      else if ((part.kind == PartKind::TruncatedValue) && detail::is_ascii(_truncated(value, part.specs)))
      {
        // Written in place like a padded value, as fmt would decode every code point to measure it
        out = _write_truncated(out, value, part.specs);
      }
      else
      {
        // fmt writes to the buffer itself, and can grow it. The parts after it get their room again
        _formatted_log_message_buffer.try_resize(
          static_cast<size_t>(out - _formatted_log_message_buffer.data()));
        _write_formatted(fmtquill::appender{_formatted_log_message_buffer}, value, part.specs);

        if (&part == &_format_parts.back() && !_ends_with_message)
        {
          // Only the trailing literal is left. It is appended without the room of a copy of a
          // fixed size, so that a statement that fmt wrote up to the capacity does not grow the
          // buffer again
          detail::append_to_buffer(
            _formatted_log_message_buffer,
            std::string_view{_literal_buffer.data() + _trailing_literal_pos, _trailing_literal_size});
          return std::string_view{_formatted_log_message_buffer.data(),
                                  _formatted_log_message_buffer.size()};
        }

        uint64_t room = _room_from(&part + 1);
        if (_ends_with_message)
        {
          room += _message_literal_size;
          room += log_msg.size();
          room += _ends_with_mdc ? record.mdc.size() : 0;
        }
        out = _reserve_formatted_log_message(room);
      }
    }

    if (_ends_with_message)
    {
      out = _write_literal(out, _literal_buffer.data() + (_trailing_literal_pos - _message_literal_size),
                           _message_literal_size);
      if (!log_msg.empty())
      {
        std::memcpy(out, log_msg.data(), log_msg.size());
        out += log_msg.size();
      }

      if (_ends_with_mdc && !record.mdc.empty())
      {
        std::memcpy(out, record.mdc.data(), record.mdc.size());
        out += record.mdc.size();
      }
    }

    out = _write_literal(out, _literal_buffer.data() + _trailing_literal_pos, _trailing_literal_size);
    _formatted_log_message_buffer.try_resize(static_cast<size_t>(out - _formatted_log_message_buffer.data()));

    return std::string_view{_formatted_log_message_buffer.data(), _formatted_log_message_buffer.size()};
  }

private:
  PatternFormatterOptions _options;
  std::string _literal_buffer;
  std::vector<FormatPart> _format_parts;
  size_t _trailing_literal_pos{0};
  size_t _trailing_literal_size{0};
  size_t _message_literal_size{0}; /** The literal before a trailing %(message), see _set_pattern() */
  uint64_t _fixed_room{0}; /** The room a statement takes beyond its values, see _set_pattern() */

  std::array<std::string_view, Attribute::ATTR_NR_ITEMS> _attribute_values{};
  std::bitset<Attribute::ATTR_NR_ITEMS> _is_set_in_pattern;
  bool _has_other_attributes{false};
  bool _has_values_not_copied{false}; /** A part is written by fmt or truncated, see _format() */
  bool _is_timestamp_written_in_place{false}; /** %(time) without format specs, see _format() */
  bool _starts_with_timestamp{false}; /** %(time) is written before the parts, see _set_pattern() */
  bool _message_with_newline{false}; /** The pattern is only %(message) with a new line, see format() */
  bool _ends_with_message{false}; /** %(message) is written after the parts, see _set_pattern() */
  bool _ends_with_mdc{false};     /** %(mdc) follows the trailing %(message), see _set_pattern() */

  /** class responsible for formatting the timestamp */
  detail::TimestampFormatter _timestamp_formatter;

  /** The buffer where we store each formatted string, also stored as class member to avoid
   * re-allocations **/
  fmtquill::basic_memory_buffer<char, 512> _formatted_log_message_buffer;
  fmtquill::basic_memory_buffer<char, 512> _formatted_named_args_buffer;
  std::string _processed_tags;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
