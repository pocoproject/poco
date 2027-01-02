/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/StringFromTime.h"
#include "quill/bundled/fmt/format.h"
#include "quill/core/Attributes.h"
#include "quill/core/BufferUtilities.h"
#include "quill/core/Common.h"
#include "quill/core/QuillError.h"

#ifndef QUILL_MODULE
  #include <array>
  #include <chrono>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <string>
  #include <string_view>
  #include <utility>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{

/**
 * Formats a timestamp given a format string as a pattern. The format pattern uses the
 * same format specifiers as strftime() but with the following additional specifiers :
 * 1) %Qms - Milliseconds
 * 2) %Qus - Microseconds
 * 3) %Qns - Nanoseconds
 * @note %Qms, %Qus, %Qns specifiers are mutually exclusive, and the one that is used can appear
 * once e.g. given : "%I:%M.%Qms%p" the output would be "03:21.343PM"
 */
class TimestampFormatter
{
private:
  enum AdditionalSpecifier : uint8_t
  {
    None,
    Qms,
    Qus,
    Qns
  };

public:
  /***/
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE explicit TimestampFormatter(std::string time_format,
                                                                  Timezone timestamp_timezone = Timezone::LocalTime)
    : _time_format(std::move(time_format)), _timestamp_timezone(timestamp_timezone)
  {
    QUILL_ASSERT(
      _timestamp_timezone == Timezone::LocalTime || _timestamp_timezone == Timezone::GmtTime,
      "Invalid timezone type in TimestampFormatter constructor, must be LocalTime or GmtTime");

    size_t specifier_begin{std::string::npos};
    for (size_t i = 1; i < specifier_name.size(); ++i)
    {
      size_t const pos = StringFromTime::_find_unescaped_modifier(_time_format, specifier_name[i]);
      if (pos == std::string::npos)
      {
        continue;
      }

      if (specifier_begin != std::string::npos)
      {
        QUILL_THROW(QuillError{"format specifiers %Qms, %Qus and %Qns are mutually exclusive"});
      }

      _additional_format_specifier = static_cast<AdditionalSpecifier>(i);
      specifier_begin = pos;
    }

    // With no fractional field the first part is the whole pattern.
    std::string uncached_specifier =
      _strftime_part_1.init(_time_format.substr(0, specifier_begin), _timestamp_timezone);

    if (specifier_begin != std::string::npos)
    {
      std::string const format_part_2 = _time_format.substr(specifier_begin + specifier_length);

      // Another one of the three is rejected above. The same one again would reach strftime(),
      // which does not know it
      if (StringFromTime::_find_unescaped_modifier(
            format_part_2, specifier_name[_additional_format_specifier]) != std::string::npos)
      {
        QUILL_THROW(QuillError{"format specifiers %Qms, %Qus and %Qns can be used only once"});
      }

      if (!format_part_2.empty())
      {
        std::string part_2_uncached_specifier = _strftime_part_2.init(format_part_2, _timestamp_timezone);
        _has_format_part_2 = true;

        if (uncached_specifier.empty())
        {
          uncached_specifier = std::move(part_2_uncached_specifier);
        }
      }
    }

    if (!uncached_specifier.empty())
    {
      _warning = "Timestamp pattern \"" + _time_format + "\" contains `" + uncached_specifier +
        "`, which the cached timestamp formatter cannot update, so every timestamp is formatted "
        "with strftime() instead. Use plain specifiers such as %H, %M and %S to keep the faster "
        "cached formatting";
    }
  }

  /***/
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT std::string_view format_timestamp(std::chrono::nanoseconds time_since_epoch)
  {
    size_t const size = prepare_timestamp(time_since_epoch);
    _formatted_date.try_resize(size);
    (void)write_timestamp(_formatted_date.data());
    return std::string_view{_formatted_date.data(), size};
  }

  /**
   * Formats a timestamp in two steps, for a caller that writes it into its own buffer: this one,
   * and then write_timestamp()
   * @return the size of the formatted timestamp
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT size_t prepare_timestamp(std::chrono::nanoseconds time_since_epoch)
  {
    int64_t const timestamp_ns = time_since_epoch.count();

    // convert timestamp to seconds
    int64_t const timestamp_secs = timestamp_ns / 1'000'000'000;

    // Note: assumes timestamp_ns >= 0 (post-epoch). Pre-epoch timestamps are not supported.
    _fractional_seconds = static_cast<uint32_t>(timestamp_ns - (timestamp_secs * 1'000'000'000));

    // The strftime parts are cached strings, which stay valid until the next call
    _part_1 = &_strftime_part_1.format_timestamp(timestamp_secs);
    _prepared_size = _part_1->size() + fractional_digits[_additional_format_specifier];

    if (_has_format_part_2)
    {
      _part_2 = &_strftime_part_2.format_timestamp(timestamp_secs);
      _prepared_size += _part_2->size();
    }

    return _prepared_size;
  }

  /** @return the size of the timestamp of the last prepare_timestamp() */
  QUILL_NODISCARD size_t prepared_size() const noexcept { return _prepared_size; }

  /**
   * Writes the timestamp of the last prepare_timestamp() to `dest`, which has room for it
   * @return the end of the timestamp in `dest`
   */
  QUILL_ATTRIBUTE_HOT char* write_timestamp(char* dest) const noexcept
  {
    dest = copy_bytes(dest, _part_1->data(), _part_1->size());

    if (_additional_format_specifier == AdditionalSpecifier::Qms)
    {
      dest = _write_fractional_seconds(dest, _fractional_seconds / 1'000'000, 3);
    }
    else if (_additional_format_specifier == AdditionalSpecifier::Qus)
    {
      dest = _write_fractional_seconds(dest, _fractional_seconds / 1'000, 6);
    }
    else if (_additional_format_specifier == AdditionalSpecifier::Qns)
    {
      dest = _write_fractional_seconds(dest, _fractional_seconds, 9);
    }

    if (_has_format_part_2)
    {
      dest = copy_bytes(dest, _part_2->data(), _part_2->size());
    }

    return dest;
  }

  /***/
  QUILL_NODISCARD std::string const& time_format() const noexcept { return _time_format; }

  /***/
  QUILL_NODISCARD Timezone timestamp_timezone() const noexcept { return _timestamp_timezone; }

  /**
   * @return empty, or a warning that the pattern is formatted with strftime() on every call
   */
  QUILL_NODISCARD std::string const& warning() const noexcept { return _warning; }

private:
  // Independent groups of three digits for the three supported precisions.
  static char* _write_fractional_seconds(char* dest, uint32_t value, uint32_t digits) noexcept
  {
    static constexpr auto triples = []() constexpr
    {
      std::array<char, 3000> table{};
      for (size_t i = 0; i < 1000; ++i)
      {
        table[3 * i] = static_cast<char>('0' + i / 100);
        table[3 * i + 1] = static_cast<char>('0' + i / 10 % 10);
        table[3 * i + 2] = static_cast<char>('0' + i % 10);
      }
      return table;
    }();

    if (digits == 9)
    {
      std::memcpy(dest, triples.data() + (value / 1000000 % 1000) * 3, 3);
      dest += 3;
    }
    if (digits >= 6)
    {
      std::memcpy(dest, triples.data() + (value / 1000 % 1000) * 3, 3);
      dest += 3;
    }
    std::memcpy(dest, triples.data() + (value % 1000) * 3, 3);
    return dest + 3;
  }

private:
  /** Contains the additional specifier name, at the same index as the enum **/
  static constexpr std::array<char const*, 4> specifier_name{"", "%Qms", "%Qus", "%Qns"};

  /** All special specifiers have same length at the moment **/
  static constexpr size_t specifier_length = 4u;

  /** The fractional digits of each specifier, at the same index as the enum **/
  static constexpr std::array<size_t, 4> fractional_digits{0, 3, 6, 9};

  std::string _time_format;
  std::string _warning;
  fmtquill::basic_memory_buffer<char, 32> _formatted_date;

  /** Strftime cache for both parts of the string */
  StringFromTime _strftime_part_1;
  StringFromTime _strftime_part_2;

  /** Timezone, Local time by default **/
  Timezone _timestamp_timezone;

  /** The timestamp of the last prepare_timestamp() */
  std::string const* _part_1{nullptr};
  std::string const* _part_2{nullptr};
  size_t _prepared_size{0};
  uint32_t _fractional_seconds{0};

  /** fractional seconds */
  AdditionalSpecifier _additional_format_specifier{AdditionalSpecifier::None};
  bool _has_format_part_2{false};
};

} // namespace detail

QUILL_END_NAMESPACE
