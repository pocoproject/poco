/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/NamedArgsFormat.h"
#include "quill/core/Attributes.h"
#include "quill/core/BufferUtilities.h"
#include "quill/core/ByteScan.h"
#include "quill/core/DynamicFormatArgStore.h"
#include "quill/core/MacroMetadata.h"
#include "quill/core/QuillError.h"

#include "quill/bundled/fmt/format.h"

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <functional>
  #include <string>
  #include <string_view>
  #include <type_traits>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * What the backend and CompactLogReader share to build the text of a record from its arguments, so
 * that a compact log reads as the text log of the same records.
 */

/** Evaluates BackendOptions::check_printable_char once for each byte value */
QUILL_NODISCARD inline PrintableChars make_printable_chars(std::function<bool(char)> const& check_printable_char)
{
  PrintableChars printable_chars;

  for (size_t c = 0; c < printable_chars.printable.size(); ++c)
  {
    // A predicate that throws for a byte marks it non-printable instead of terminating here,
    // in the backend startup, for a byte the application may never log
    QUILL_TRY
    {
      printable_chars.printable[c] = check_printable_char(static_cast<char>(static_cast<unsigned char>(c)));
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL() {}
#endif
  }

  // Terminals can take the C1 control characters, U+0080 to U+009F, for the escape sequences
  // that start with ESC: U+009B is ESC [. A check that rejects ESC does not want them either
  printable_chars.escapes_c1_controls = printable_chars.printable[0xC2] && !printable_chars.printable[0x1B];
  if (printable_chars.escapes_c1_controls)
  {
    printable_chars.printable[0xC2] = false;
  }

  printable_chars.printable_ascii = true;
  for (size_t c = ' '; c <= '~'; ++c)
  {
    printable_chars.printable_ascii &= printable_chars.printable[c];
  }

  return printable_chars;
}

/** @return true if the text had non-printable characters, which are replaced with their hex values */
template <typename TFormattedMsg>
bool sanitize_non_printable_chars(TFormattedMsg& formatted_msg, PrintableChars const& printable_chars)
{
  if (!printable_chars.contains_non_printable(std::string_view{formatted_msg.data(), formatted_msg.size()}))
  {
    return false;
  }

  // in this rare event we will replace the non-printable chars with their hex values
  std::string const formatted_msg_copy = {formatted_msg.data(), formatted_msg.size()};
  formatted_msg.clear();

  size_t pos{0};
  while (pos != formatted_msg_copy.size())
  {
    size_t const escape_size = printable_chars.escape_size(formatted_msg_copy, pos);
    if (escape_size == 0)
    {
      formatted_msg.push_back(formatted_msg_copy[pos]);
      ++pos;
      continue;
    }

    // convert non-printable character to hex
    for (size_t const end = pos + escape_size; pos != end; ++pos)
    {
      unsigned char const byte = static_cast<unsigned char>(formatted_msg_copy[pos]);
      constexpr char hex[] = "0123456789ABCDEF";
      formatted_msg.push_back('\\');
      formatted_msg.push_back('x');
      formatted_msg.push_back(hex[(byte >> 4) & 0xF]);
      formatted_msg.push_back(hex[byte & 0xF]);
    }
  }
  return true;
}

/** @return the text that takes the place of a message that could not be formatted */
QUILL_NODISCARD QUILL_ATTRIBUTE_COLD inline std::string make_format_error_message(MacroMetadata const& macro_metadata,
                                                                                  char const* error_description)
{
  return fmtquill::format(R"([Could not format log statement. message: "{}", location: "{}", error: "{}"])",
                          macro_metadata.message_format(), macro_metadata.short_source_location(),
                          error_description);
}

/**
 * Sets the names of the named arguments of a record, with empty values
 * @param user_arg_count the number of arguments of the log statement, without the occurrence count
 * that a rate-limited record has after them
 */
inline void set_named_arg_names(std::vector<std::pair<std::string, std::string>>& named_args,
                                std::vector<std::pair<std::string, std::string>> const& arg_names,
                                size_t user_arg_count, bool is_rate_limited)
{
  named_args.resize(arg_names.size());

  // We first populate the arg names in the transit buffer
  for (size_t i = 0; i < arg_names.size(); ++i)
  {
    named_args[i].first = arg_names[i].first;
    named_args[i].second.clear();
  }

  for (size_t i = arg_names.size(); i < user_arg_count; ++i)
  {
    // we do not have a named_arg for the argument value here so we just append its index as a
    // placeholder, suffixed if a named argument already uses it, e.g. "{_1}" logged with two values
    named_args.push_back(std::pair<std::string, std::string>(
      make_unique_named_arg_key(named_args, fmtquill::format("_{}", i)), std::string{}));
  }

  if (is_rate_limited)
  {
    named_args.push_back(
      std::pair<std::string, std::string>{make_unique_named_arg_key(arg_names, "occurred"), {}});
  }
}

/** Writes the common default-formatted values into the string the record owns. */
struct NamedValueWriter
{
  void operator()(fmtquill::string_view text) const
  {
    if (text.size() != 0)
    {
      value.assign(text.data(), text.size());
    }
  }

  template <typename T>
  void operator()(T arg) const
  {
    if constexpr (std::is_same_v<T, int> || std::is_same_v<T, unsigned int> ||
                  std::is_same_v<T, long long> || std::is_same_v<T, unsigned long long>)
    {
      fmtquill::format_int const digits{arg};
      value.assign(digits.data(), digits.size());
    }
    else
    {
      fmtquill::detail::default_arg_formatter<char>{fmtquill::appender{buffer}}(arg);
      value.assign(buffer.data(), buffer.size());
    }
  }

  std::string& value;
  fmtquill::memory_buffer& buffer;
};

/**
 * Formats each named-arg value individually. A value with a format spec is formatted with all the
 * arguments of the statement, as in the message: a formatter of its own can read the other
 * arguments through its format context, e.g. a precision. fmt gives a field without a spec no
 * other arguments.
 * @param user_arg_count the number of arguments of the log statement. A rate-limited record has
 * its occurrence count after them, which is the value of the last named arg
 * @param value_buffer scratch buffer for the values that fmt formats before they are copied into
 * their strings; strings and integers of {} fields are written to their strings directly
 */
inline void format_named_arg_values(std::vector<std::pair<std::string, std::string>> const& orig_arg_names,
                                    std::vector<std::pair<std::string, std::string>>& named_args,
                                    DynamicFormatArgStore const& format_args_store,
                                    size_t user_arg_count, fmtquill::memory_buffer& value_buffer)
{
  // Written first, so that the count is kept when formatting a value of the statement throws
  if (user_arg_count < static_cast<size_t>(format_args_store.size()))
  {
    format_args_store.data()[user_arg_count].visit(NamedValueWriter{named_args.back().second, value_buffer});
  }

  fmtquill::format_args const format_args{format_args_store.data(), static_cast<int>(user_arg_count)};

  for (size_t i = 0; i < user_arg_count; ++i)
  {
    value_buffer.clear();

    // orig_arg_names[i].second stores the normalized format syntax, for example ":.2f" or ":{}".
    if ((i < orig_arg_names.size()) && !orig_arg_names[i].second.empty())
    {
      std::string_view const spec = std::string_view{orig_arg_names[i].second}.substr(1);
      fmtquill::basic_memory_buffer<char, 64> field_spec;
      append_to_buffer(field_spec, spec);
      field_spec.push_back('}');

      // Start after the field's automatic index, just as in the full message. Custom
      // formatters can inspect both the original spec and the complete argument list.
      char const* const begin = field_spec.data();
      char const* const end = begin + field_spec.size();
      fmtquill::detail::format_handler<char> handler{
        fmtquill::format_parse_context{fmtquill::string_view{begin, field_spec.size()}, static_cast<int>(i + 1)},
        fmtquill::format_context{fmtquill::appender{value_buffer}, format_args}};
      if (handler.on_format_specs(static_cast<int>(i), begin, end) != end - 1)
      {
        fmtquill::report_error("unknown format specifier");
      }
      named_args[i].second.assign(value_buffer.data(), value_buffer.size());
    }
    else
    {
      format_args_store.data()[i].visit(NamedValueWriter{named_args[i].second, value_buffer});
    }
  }
}

/**
 * @param format_spec empty, or starts with a colon, e.g. ":.2f"
 * @return true if the spec writes a number in decimal and without padding, as JSON has it
 */
QUILL_NODISCARD inline bool is_json_number_spec(std::string const& format_spec)
{
  auto const is_digit = [](char c) { return (c >= '0') && (c <= '9'); };

  // A digit after the colon is a width
  return (format_spec.size() < 2) ||
    (!is_digit(format_spec[1]) && (format_spec.find_first_not_of(".0123456789deEfFgG", 1) == std::string::npos));
}

/**
 * @param arg_count the number of arguments of the record, with the occurrence count of a
 * rate-limited record, which is the last argument and the last value
 * @param is_number_or_bool tells the type of the argument at an index
 * @return LogRecord::unquoted_named_args for the values of `named_args`
 */
template <typename TIsNumberOrBool>
QUILL_NODISCARD uint64_t get_unquoted_named_args(std::vector<std::pair<std::string, std::string>> const& named_args,
                                                 std::vector<std::pair<std::string, std::string>> const& arg_names,
                                                 size_t arg_count, TIsNumberOrBool is_number_or_bool)
{
  uint64_t unquoted_named_args{0};

  for (size_t i = 0; (i < arg_count) && (i < 64); ++i)
  {
    std::string const& value = named_args[i].second;

    // Not for "nan" and "inf", which JSON does not have. "true" and "false" end with an e. A
    // value is empty when the statement has fewer arguments than names
    if (is_number_or_bool(i) && !value.empty() &&
        (((value.back() >= '0') && (value.back() <= '9')) || (value.back() == 'e')) &&
        ((i >= arg_names.size()) || is_json_number_spec(arg_names[i].second)))
    {
      unquoted_named_args |= uint64_t{1} << i;
    }
  }

  return unquoted_named_args;
}

/** Sanitizes the values of the named arguments, as sanitize_non_printable_chars() does the message */
inline void sanitize_named_arg_values(std::vector<std::pair<std::string, std::string>>& named_args,
                                      uint64_t& unquoted_named_args, PrintableChars const& printable_chars)
{
  uint64_t named_arg_bit{1};

  for (auto& named_arg : named_args)
  {
    bool is_changed{true};

    QUILL_TRY { is_changed = sanitize_non_printable_chars(named_arg.second, printable_chars); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // The sanitized value did not get its memory. It is left empty, like a value that fails
      // to format, rather than written with the characters it must not have
      named_arg.second.clear();
    }
#endif

    if (is_changed)
    {
      // JSON cannot have the value without quotes anymore, e.g. when -1 became \x2D1
      unquoted_named_args &= ~named_arg_bit;
    }

    named_arg_bit <<= 1;
  }
}
} // namespace detail

QUILL_END_NAMESPACE
