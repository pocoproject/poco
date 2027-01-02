/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <string>
  #include <string_view>
#endif

// Defined where the compiler offers __builtin_is_constant_evaluated(), which Clang 8 does not.
// Asked with __has_builtin where the preprocessor has it, else known for GCC 9 and MSVC, but not
// under nvcc, whose front end can lack it with a host compiler that has it
#if defined(__has_builtin)
  #if __has_builtin(__builtin_is_constant_evaluated)
    #define QUILL_DETAIL_HAS_IS_CONSTANT_EVALUATED
  #endif
#elif !defined(__CUDACC__) &&                                                                      \
  ((defined(__GNUC__) && (__GNUC__ >= 9)) || (defined(_MSC_VER) && (_MSC_VER >= 1928)))
  #define QUILL_DETAIL_HAS_IS_CONSTANT_EVALUATED
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * @return a view of `str`, measured with the builtin where it is a constant. The logging macros
 * construct the metadata of each statement in a constant evaluation, where libstdc++ measures a
 * C string with a loop that calls a function for each character. GCC cannot measure a string
 * generated into a constexpr array with the builtin, so that one still takes the loop
 */
QUILL_NODISCARD constexpr std::string_view c_string_view(char const* str) noexcept
{
#if defined(__GNUC__) || defined(__clang__)
  if (__builtin_constant_p(__builtin_strlen(str)))
  {
    return std::string_view{str, __builtin_strlen(str)};
  }
#endif
  return std::string_view{str};
}

/**
 * @return true if a JSON string escapes a '"' or '\\' of `str`, which ends with a null character. In a
 * constant evaluation a loop over the characters costs far more than the builtin, see c_string_view()
 */
QUILL_NODISCARD constexpr bool needs_json_escape(char const* str, size_t size) noexcept
{
#if defined(__GNUC__) || defined(__clang__)
  if (__builtin_constant_p(__builtin_strchr(str, '"') == nullptr))
  {
    return (__builtin_strchr(str, '"') != nullptr) || (__builtin_strchr(str, '\\') != nullptr);
  }
#endif
  return (std::char_traits<char>::find(str, size, '"') != nullptr) ||
    (std::char_traits<char>::find(str, size, '\\') != nullptr);
}

/**
 * @return true in a constant evaluation, e.g. the one of the metadata of a logging macro, and
 * false at run time, also where the compiler cannot tell: a scan can then find a fact only at
 * compile time without costing the metadata that is constructed at run time
 */
QUILL_NODISCARD constexpr bool is_constant_evaluated() noexcept
{
#if defined(QUILL_DETAIL_HAS_IS_CONSTANT_EVALUATED)
  return __builtin_is_constant_evaluated();
#else
  return false;
#endif
}
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * Captures and stores information about a logging event in compile time
 */
class MacroMetadata
{
public:
  enum Event : uint8_t
  {
    None,
    Log,
    InitBacktrace,
    FlushBacktrace,
    Flush,
    LogWithRuntimeMetadataDeepCopy,
    LogWithRuntimeMetadataHybridCopy,
    LogWithRuntimeMetadataShallowCopy,
    LogWithStaticRuntimeMetadata,
    LoggerRemovalRequest,
    Metric,
    MdcSet,
    MdcErase,
    MdcClear,
    DynamicMetric,
    Binary,
    MdcPush,
    MdcPop
  };

  /**
   * The Event::Log of the logging macros. A type of its own, so that only a macro with a std::string
   * format string gets the compile error below, and code that builds a MacroMetadata from one does not
   */
  enum MacroEvent : uint8_t
  {
    MacroLog,
    RateLimitedMacroLog
  };

  constexpr MacroMetadata() = default;

  constexpr MacroMetadata(char const* source_location, char const* caller_function,
                          char const* message_format, char const* tags, LogLevel log_level,
                          Event event, bool is_rate_limited = false) noexcept
    : MacroMetadata(detail::c_string_view(source_location), caller_function,
                    detail::c_string_view(message_format), tags, log_level, event, is_rate_limited)
  {
  }

  /** Constructs the metadata of a logging macro */
  constexpr MacroMetadata(char const* source_location, char const* caller_function, char const* message_format,
                          char const* tags, LogLevel log_level, MacroEvent event) noexcept
    : MacroMetadata{detail::c_string_view(source_location),
                    caller_function,
                    detail::c_string_view(message_format),
                    tags,
                    log_level,
                    Event::Log,
                    event == RateLimitedMacroLog}
  {
  }

  /** For a logging macro whose format string is a constexpr std::string_view, or converts to one */
  constexpr MacroMetadata(std::string_view source_location, char const* caller_function,
                          std::string_view message_format, char const* tags, LogLevel log_level,
                          MacroEvent event) noexcept
    : MacroMetadata{source_location, caller_function, message_format, tags, log_level, Event::Log, event == RateLimitedMacroLog}
  {
  }

  /**
   * For a logging macro whose format string is a std::string, to say what to write instead
   */
  template <typename TTraits, typename TAllocator>
  constexpr MacroMetadata(char const*, char const*, std::basic_string<char, TTraits, TAllocator> const&,
                          char const*, LogLevel, MacroEvent) noexcept
  {
    static_assert(
      sizeof(TAllocator) == 0,
      "\n\n"
      "The format string of a log statement must be a string literal, not a std::string.\n"
      "To log a std::string, write LOG_INFO(logger, \"{}\", text).\n"
      "For a format string that is known only at run time, use QUILL_LOG_RUNTIME_METADATA with "
      "format.c_str().\n");
  }

  QUILL_NODISCARD char const* source_location() const noexcept { return _source_location; }

  QUILL_NODISCARD char const* caller_function() const noexcept { return _caller_function; }

  QUILL_NODISCARD char const* message_format() const noexcept { return _message_format; }

  /**
   * The length of message_format(). It is calculated with the metadata, at compile time for the
   * logging macros, so that the backend does not measure the format string of every record.
   *
   * It is one of the facts that the metadata stores about its strings, like has_named_args() and
   * the positions of the file name and line. The strings must therefore not change while the
   * metadata is used: code that builds a MacroMetadata itself, e.g. for Logger::log_statement(),
   * constructs a new one for another format string instead of writing it to the same buffer.
   */
  QUILL_NODISCARD constexpr size_t message_format_size() const noexcept
  {
    return _message_format_size;
  }

  QUILL_NODISCARD char const* line() const noexcept
  {
    if (QUILL_UNLIKELY(_source_location[_colon_separator_pos] == '\0'))
    {
      return _source_location + _colon_separator_pos;
    }

    return _source_location + _colon_separator_pos + 1;
  }

  QUILL_NODISCARD constexpr std::string_view full_path() const noexcept
  {
    return std::string_view{_source_location, _colon_separator_pos};
  }

  QUILL_NODISCARD constexpr std::string_view file_name() const noexcept
  {
    return std::string_view{_source_location + _file_name_pos,
                            static_cast<size_t>(_colon_separator_pos - _file_name_pos)};
  }

  QUILL_NODISCARD char const* short_source_location() const noexcept
  {
    return _source_location + _file_name_pos;
  }

  QUILL_NODISCARD LogLevel log_level() const noexcept { return _log_level; }

  QUILL_NODISCARD char const* tags() const noexcept { return _tags; }

  /**
   * @return true if a replacement field, including one nested in a format spec such as the
   * width in "{:{width}}", starts with a name rather than an index or its format spec.
   */
  QUILL_NODISCARD constexpr bool has_named_args() const noexcept
  {
    return (_format_flags & _named_args_flag) != 0;
  }

  /**
   * @return true if each brace of message_format() is in a "{}" field, e.g. "price: {} qty: {}" or
   * a message without fields. Its arguments are then formatted in order without format specs
   */
  QUILL_NODISCARD constexpr bool has_only_empty_fields() const noexcept
  {
    return (_format_flags & _only_empty_fields_flag) != 0;
  }

  /** True when the format scan ruled out both replacement fields and escaped braces. */
  QUILL_NODISCARD constexpr bool has_no_braces() const noexcept
  {
    return (_format_flags & _no_braces_flag) != 0;
  }

  /**
   * @return true if the scan confirmed printable ASCII, from ' ' to '~'. It can be false for
   * a printable format string with named fields or one that fmt rejects
   */
  QUILL_NODISCARD constexpr bool has_printable_ascii_format() const noexcept
  {
    return (_format_flags & _printable_ascii_flag) != 0;
  }

  /**
   * @return true if message_format() can be written between the quotes of a JSON string as it is:
   * printable ASCII without '"' or '\\'. It is true also for a format string with named fields.
   * It is found only for metadata constructed at compile time, e.g. the one of a logging macro
   */
  QUILL_NODISCARD constexpr bool has_json_safe_format() const noexcept
  {
    return (_format_flags & _json_safe_flag) != 0;
  }

  /**
   * @return true for the metadata built for one record, e.g. of a macro-free call, LOG_DYNAMIC, or
   * CompactLogReader. Its address and strings are the ones of another record after that, while the
   * metadata of the other logging macros is the same until their library is unloaded
   */
  QUILL_NODISCARD bool is_temporary() const noexcept
  {
    return (_format_flags & _temporary_flag) != 0;
  }

  /** Marks the metadata as is_temporary() */
  void set_temporary() noexcept
  {
    _format_flags = static_cast<uint8_t>(_format_flags | _temporary_flag);
  }

  /**
   * @return the number of fields of message_format() that take the next argument, e.g. "{}",
   * "{:.2f}" or "{name}". It is found only for metadata constructed at compile time, and leaves out
   * the fields with an index and the ones inside a field, e.g. the width in "{:{}}"
   */
  QUILL_NODISCARD constexpr uint8_t num_fields() const noexcept { return _num_fields; }

  QUILL_NODISCARD Event event() const noexcept { return _event; }

  QUILL_NODISCARD bool is_rate_limited() const noexcept { return _is_rate_limited; }

  /** The flags of message_format(), for the constructor below */
  QUILL_NODISCARD constexpr uint8_t format_flags() const noexcept { return _format_flags; }

  /**
   * Constructs the metadata from the lengths, positions and format_flags() that were found at
   * compile time for the strings of a macro-free call, so the backend does not find them again.
   */
  constexpr MacroMetadata(char const* source_location, uint16_t colon_separator_pos,
                          uint16_t file_name_pos, char const* caller_function, char const* message_format,
                          uint32_t message_format_size, uint8_t format_flags, char const* tags,
                          LogLevel log_level, Event event, bool is_rate_limited = false) noexcept
    : _source_location(source_location),
      _caller_function(caller_function),
      _message_format(message_format),
      _tags(tags),
      _message_format_size(message_format_size),
      _colon_separator_pos(colon_separator_pos),
      _file_name_pos(file_name_pos),
      _log_level(log_level),
      _event(event),
      _is_rate_limited(is_rate_limited),
      _format_flags(format_flags)
  {
  }

  /**
   * Constructs the metadata from strings whose lengths are known, e.g. std::string, which must end
   * with a null character as source_location() and message_format() return them as C strings.
   *
   * The strings are measured once, here or in the views of the other constructor. The macro-free
   * functions construct the metadata of every record at run time, where measuring a string is a
   * call to strlen() and the positions below are found from the end of the source location: the
   * file name and the line follow a path that is usually much longer than both.
   */
  constexpr MacroMetadata(std::string_view source_location, char const* caller_function,
                          std::string_view message_format, char const* tags, LogLevel log_level,
                          Event event, bool is_rate_limited = false) noexcept
    : _source_location(source_location.data()),
      _caller_function(caller_function),
      _message_format(message_format.data()),
      _tags(tags),
      _message_format_size(static_cast<uint32_t>(message_format.size())),
      _colon_separator_pos(_calc_colon_separator_pos(source_location)),
      _file_name_pos(_calc_file_name_pos(source_location)),
      _log_level(log_level),
      _event(event),
      _is_rate_limited(is_rate_limited),
      _format_flags(_scan_format(message_format, _num_fields))
  {
  }

private:
  /** The flags that _scan_format() finds in a format string, and set_temporary() */
  static constexpr uint8_t _named_args_flag{1u};
  static constexpr uint8_t _only_empty_fields_flag{2u};
  static constexpr uint8_t _printable_ascii_flag{4u};
  static constexpr uint8_t _json_safe_flag{8u};
  static constexpr uint8_t _no_braces_flag{16u};
  static constexpr uint8_t _temporary_flag{32u};

  /**
   * Detect named arguments, formats with only "{}" fields and formats without braces in one
   * pass. For positional formats, also check for printable ASCII. Check JSON safety and count the
   * fields only at compile time, as the macro-free functions can construct metadata for every record.
   */
  QUILL_NODISCARD static constexpr uint8_t _scan_format(std::string_view fmt, uint8_t& num_fields) noexcept
  {
    // Index the characters through a pointer: a constant evaluation calls each std::string_view
    // member as a function, for every character of every log statement
    char const* const data = fmt.data();
    size_t const size = fmt.size();
    // Not const: the initializer of a const bool is itself a constant evaluation, where
    // is_constant_evaluated() is always true
    bool is_compile_time{detail::is_constant_evaluated()};
    bool const is_json_safe = is_compile_time && !detail::needs_json_escape(data, size);
    bool has_named_args{false};
    uint8_t field_flags{_only_empty_fields_flag | _no_braces_flag};
    bool is_printable_ascii{true};
    size_t depth{0};
    size_t pos{0};

    while (pos < size)
    {
      char const c = data[pos];
      ++pos;

      // The most common case, printable ASCII below the braces, takes the fewest tests: each test
      // costs much more in a constant evaluation, which runs for every log statement
      if ((c >= ' ') && (c < '{'))
      {
        continue;
      }

      if (c == '}')
      {
        // A '}' that does not close a "{}" field, escaped or not
        field_flags = 0;

        if (depth != 0)
        {
          --depth;
        }
        continue;
      }

      if (c != '{')
      {
        // '|' and '~' are the printable ASCII characters left
        is_printable_ascii = is_printable_ascii && ((c == '|') || (c == '~'));
        continue;
      }

      if (pos >= size)
      {
        return has_named_args ? _named_args_flag : 0u;
      }

      // first character after the {
      char const fc = data[pos];
      if (fc == '}')
      {
        field_flags &= _only_empty_fields_flag;
        ++pos;

        if (is_compile_time && (depth == 0))
        {
          ++num_fields;
        }
        continue;
      }

      field_flags = 0;

      if (fc == '{')
      {
        // this means first '{' was escaped, so we ignore both of them. Inside a field their meaning
        // depends on its formatter: expect a '}' for each, to count too few fields and never too many
        ++pos;

        if (depth != 0)
        {
          depth += 2;
        }
        continue;
      }

      if (is_compile_time)
      {
        if ((depth == 0) && ((fc < '0') || (fc > '9')))
        {
          ++num_fields;
        }
        ++depth;
      }

      // Scan on from the first character instead of skipping to the closing '}', so a nested field
      // such as the dynamic width in "{:{}} {name}" cannot hide a named field that follows it
      if ((fc >= 'a' && fc <= 'z') || (fc >= 'A' && fc <= 'Z') || (fc == '_') ||
          (static_cast<unsigned char>(fc) >= 0x80))
      {
        // The first one is enough at run time
        if (!is_compile_time)
        {
          return _named_args_flag;
        }

        // Scan on for the number of fields, and for the JSON sinks, which write the format string
        // of a named args message
        has_named_args = true;
      }
    }

    uint8_t const json_safe = (is_printable_ascii && is_json_safe) ? _json_safe_flag : 0u;

    if (has_named_args)
    {
      return static_cast<uint8_t>(_named_args_flag | json_safe);
    }

    return static_cast<uint8_t>(field_flags | (is_printable_ascii ? _printable_ascii_flag : 0u) | json_safe);
  }

  /** @return the position after the last path separator of `str`, 0 without one */
  QUILL_NODISCARD static constexpr uint16_t _calc_file_name_pos(std::string_view str) noexcept
  {
    char const* const data = str.data();

    for (size_t i = str.size(); i > 0; --i)
    {
      char const cur = data[i - 1];

      // Windows toolchains, and builds hosted on Windows, can spell source paths with either
      if ((cur == '/') || (cur == '\\'))
      {
        return static_cast<uint16_t>(i);
      }
    }

    return 0;
  }

  /**
   * @return the position of the last ':' after the last path separator of `str`, its length
   * without one. A ':' before the file name is not the one of the line, e.g. the one of a Windows
   * drive in a source location that has no line
   */
  QUILL_NODISCARD static constexpr uint16_t _calc_colon_separator_pos(std::string_view str) noexcept
  {
    // std::string_view::rfind is only constexpr from C++20
    char const* const data = str.data();

    for (size_t i = str.size(); i > 0; --i)
    {
      char const cur = data[i - 1];

      if (cur == ':')
      {
        return static_cast<uint16_t>(i - 1);
      }

      if ((cur == '/') || (cur == '\\'))
      {
        break;
      }
    }

    return static_cast<uint16_t>(str.size());
  }

private:
  char const* _source_location{nullptr};
  char const* _caller_function{nullptr};
  char const* _message_format{nullptr};
  char const* _tags{nullptr};
  uint32_t _message_format_size{0};
  uint16_t _colon_separator_pos{0};
  uint16_t _file_name_pos{0};
  LogLevel _log_level{LogLevel::None};
  Event _event{Event::None};
  bool _is_rate_limited{false};
  uint8_t _num_fields{0};
  uint8_t _format_flags{0};
};

QUILL_END_EXPORT

static_assert(sizeof(MacroMetadata) <= detail::QUILL_CACHE_LINE_SIZE,
              "Size of MacroMetadata exceeds the cache line size");

namespace detail
{
/**
 * The record of a macro-free call whose format string is a literal, see LogFunctions.h: the
 * pointers to the strings of the call and the facts about them that the backend needs.
 *
 * A copied record holds its full line in fields.source and zero in fields.format.
 * For a literal, fields.source holds its line (low 20 bits) and file name position (high 12).
 * The other word holds the format length (low 16), file length (next 14) and format flags
 * (high 2). It is nonzero: even an empty format has the only-empty-fields flag.
 * Named args (1) and only empty fields (2) are exclusive, so 3 can represent only empty
 * fields in a printable format (6). The JSON sinks escape the format of a literal record.
 */
struct StaticRuntimeMetadata
{
  static constexpr uint32_t max_line{(1u << 20u) - 1u};
  static constexpr size_t max_fmt_len{(1u << 16u) - 1u};
  static constexpr size_t max_file_len{(1u << 14u) - 1u};
  static constexpr size_t max_file_name_pos{(1u << 12u) - 1u};

  struct PackedFields
  {
    // First, because has_literal_metadata() reads it alone right after the call site has written
    // the struct with 16-byte stores. Neoverse V2, V3 and N3 forward a store only to a load that
    // begins at its start or middle, and this is the middle of the second one
    uint32_t format;
    uint32_t source;
  };

  /** A fact above its limit makes this a copied record, with its full source line. */
  QUILL_NODISCARD static constexpr PackedFields pack(uint32_t line, size_t fmt_len, size_t file_len,
                                                     size_t file_name_pos, uint8_t format_flags) noexcept
  {
    if ((line > max_line) || (fmt_len > max_fmt_len) || (file_len > max_file_len) ||
        (file_name_pos > max_file_name_pos))
    {
      return {0, line};
    }

    uint32_t const flags = ((format_flags & 6u) == 6u) ? 3u : (format_flags & 3u);
    return {static_cast<uint32_t>(fmt_len) | (static_cast<uint32_t>(file_len) << 16u) | (flags << 30u),
            line | static_cast<uint32_t>(file_name_pos << 20u)};
  }

  /** @return true if the record refers to the literals of the call, false if it copies them */
  QUILL_NODISCARD constexpr bool has_literal_metadata() const noexcept
  {
    return fields.format != 0;
  }

  QUILL_NODISCARD constexpr uint32_t line() const noexcept { return fields.source & max_line; }

  /** @return the line of a call that copies its format string, see has_literal_metadata() */
  QUILL_NODISCARD constexpr uint32_t copied_line() const noexcept { return fields.source; }

  QUILL_NODISCARD constexpr uint32_t fmt_len() const noexcept
  {
    return fields.format & max_fmt_len;
  }

  QUILL_NODISCARD constexpr uint16_t file_len() const noexcept
  {
    return static_cast<uint16_t>((fields.format >> 16u) & max_file_len);
  }

  QUILL_NODISCARD constexpr uint16_t file_name_pos() const noexcept
  {
    return static_cast<uint16_t>(fields.source >> 20u);
  }

  QUILL_NODISCARD constexpr uint8_t format_flags() const noexcept
  {
    auto const flags = static_cast<uint8_t>(fields.format >> 30u);
    return (flags == 3u) ? static_cast<uint8_t>(6u) : flags;
  }

  char const* fmt;
  char const* file;
  char const* function;
  PackedFields fields;
};
} // namespace detail

QUILL_END_NAMESPACE
