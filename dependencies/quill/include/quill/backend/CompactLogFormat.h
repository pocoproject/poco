/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/ArgsEncoder.h"
#include "quill/core/Attributes.h"
#include "quill/core/ByteScan.h"
#include "quill/core/DynamicFormatArgStore.h"
#include "quill/core/LogLevel.h"
#include "quill/core/MacroMetadata.h"

#include "quill/bundled/fmt/format.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <array>
  #include <cmath>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <string>
  #include <string_view>
  #include <type_traits>
#endif

#if defined(_MSC_VER) && !defined(__clang__)
  #include <intrin.h>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * The format of the files of CompactFileSink, version 1.
 *
 * Read this before you change it. Files are kept, so every later version of Quill must read the
 * files of v15.0.0, and a quill-cat of v15.0.0 should read new files where it can. A reader skips
 * what it does not know of the following, so they can be added without a new version number:
 *
 * - more strings at the end of a Site or of a Context
 * - an entry with a reserved value, for information that the records can be read without, e.g. a
 *   checksum or a metric
 *
 * The number of arguments can grow too: max_compact_args is a limit of the sink, not of the format.
 *
 * Anything else needs a new version number, e.g. another CompactArgType, another way to store a
 * value, or a flag that changes how a record is read. The reader then has to read all versions, and
 * an older reader stops with an error that names the version it cannot read.
 *
 * The rest of this comment is the format. The test read_a_file_of_version_1 has a file in bytes.
 *
 * Numbers are little endian. A varint has 7 bits per byte, the lowest first, and the high bit set
 * in each byte but the last. A string is a varint length and its bytes. Times are nanoseconds since
 * 1970. The log levels have the values of LogLevel, from 0 for TraceL3 to 9 for Backtrace.
 *
 * A file is a sequence of segments. A segment depends on nothing before it: a sink starts one each
 * time it opens a file, also one that has content, and after max_compact_segment_size bytes. It is
 * a header and then entries, each of which starts with a varint, a CompactLogEntry:
 *
 * - header: compact_log_magic, whose first byte is CompactLogEntry::Segment, the version in one
 *   byte, and in 8 bytes each the time of its creation and the timestamp of its first record. A
 *   reader finds the next segment after damaged bytes by its magic, which is nowhere else in the
 *   file, see Escaped. It tells a new file at the same path by the time of its creation
 * - Site: a log statement. Its id is the number of sites before it in the segment. A varint with
 *   the size of the rest, then one byte for the log level, one for the CompactSiteFlags, a string
 *   with the CompactArgType of each argument, and the strings: source location, function, format
 *   string, tags, log level name, log level short code
 * - Context: what the following records have in common, until the next Context or UseContext. Its
 *   id is the number of contexts before it in the segment. A varint with the size of the rest, then
 *   the strings: thread id, thread name, process id, logger name, formatted MDC, and then a varint
 *   with the number of fields of the MDC, and the name and the value of each one as strings
 * - UseContext: the varint id of an earlier context, for the following records
 * - TimeGoesBack: the start of a record whose timestamp is before the one of the last record. The
 *   rest of the record follows at once, also in the same Escaped, and its nanoseconds are the ones
 *   to go back
 * - Escaped: an entry that has compact_log_magic_start, e.g. in an argument. A varint with the size
 *   of the rest, then the bytes of the entry with compact_log_escape_byte added after each
 *   compact_log_magic_start. Every entry that has it must be written so, also a reserved one
 * - FirstReserved to FirstMagicByte - 1: reserved, see above. A varint with the size of the rest,
 *   which a reader skips
 * - FirstMagicByte to FirstSite - 1: never an entry. compact_log_magic_start has them after its
 *   first byte, so the magic cannot start at the end of an entry and go on in the next one
 * - FirstSite and higher: a record, of the site with this value minus FirstSite as id. A varint
 *   with the nanoseconds since the last record or, for the first one, since the timestamp of the
 *   header. Then the arguments, or for a site with CompactSiteFlags::Message a string with the
 *   message, a varint with the number of named arguments, the name and the value of each one as
 *   strings, and LogRecord::unquoted_named_args as a varint
 *
 * The arguments are 4 bits for each one, the first one in the low half of the first byte, followed
 * by the bytes of each one:
 *
 * - SignedInteger, UnsignedInteger, Pointer: 0 to 8 is the number of bytes that follow, 9 to 15 is
 *   the value 1 to 7. A signed integer is zigzag encoded first: 0, -1, 1, -2 as 0, 1, 2, 3
 * - Boolean: the value
 * - Char: 0, and one byte
 * - Float: 0, and the 4 bytes of the value
 * - Double: 0 to 8 is the number of bytes that follow, the highest ones of the value. The others
 *   are zero. 9 to 15 is 9 more than an index in compact_decimals, which has the number of bytes
 *   that follow. They are a zigzag encoded integer, and the value is this integer divided by the
 *   power of ten, rounded to the nearest double
 * - String, Text, NumberText: 0 to 14 is the length, 15 is followed by a varint with it. Text and
 *   NumberText are already formatted, so a reader ignores the format spec of their field
 *
 * The message is the format string, in the syntax of {fmt}, with the arguments. The last argument
 * of a site with CompactSiteFlags::RateLimited is not in the format string: " (Nx)" follows the
 * message. A message that is stored has it already.
 *
 * A field with a name, e.g. {user:>8}, takes the next argument as "{}" does. When a site has one,
 * all its arguments are named arguments:
 *
 * - One without a name is _0, _1 and so on by its position. So is one that is the width or the
 *   precision of a field, as in {user:{width}}, which can have a name but does not use it
 * - The count of a rate-limited site is occurred
 * - A name that an argument before it has gets the first of _1, _2 and so on at its end that makes
 *   it a new one: the names of "{a} {a} {a}" are a, a_1 and a_2
 *
 * Bit i of unquoted_named_args is set when JSON can have the value of named argument i, of the
 * first 64, without quotes.
 */
struct CompactLogEntry
{
  enum : uint8_t
  {
    Segment = 0,
    Site = 1,
    Context = 2,
    UseContext = 3,
    TimeGoesBack = 4,
    Escaped = 5,
    FirstReserved = 6, /**< To FirstMagicByte - 1, for the entries of later versions of Quill */
    FirstMagicByte = 13,
    FirstSite = 16
  };
};

struct CompactSiteFlags
{
  enum : uint8_t
  {
    RateLimited = 1, /**< The last argument is the occurrence count */
    Message = 2      /**< The records have their message and not their arguments */
  };
};

/** 4 bits. Text is an argument with a formatter of its own, formatted with the spec of its field */
enum class CompactArgType : uint8_t
{
  SignedInteger = 0,
  UnsignedInteger = 1,
  Boolean = 2,
  Char = 3,
  Float = 4,
  Double = 5,
  String = 6,
  Pointer = 7,
  Text = 8,
  NumberText = 9 /**< As Text, for a number without a type here, e.g. long double */
};

static_assert(static_cast<int>(LogLevel::TraceL3) == 0 && static_cast<int>(LogLevel::TraceL2) == 1 &&
                static_cast<int>(LogLevel::TraceL1) == 2 && static_cast<int>(LogLevel::Debug) == 3 &&
                static_cast<int>(LogLevel::Info) == 4 && static_cast<int>(LogLevel::Notice) == 5 &&
                static_cast<int>(LogLevel::Warning) == 6 && static_cast<int>(LogLevel::Error) == 7 &&
                static_cast<int>(LogLevel::Critical) == 8 && static_cast<int>(LogLevel::Backtrace) == 9,
              "The files have the values of the log levels");

inline constexpr std::string_view compact_log_magic{"\0\x0F\x0E\x0DQLOG", 8};
inline constexpr std::string_view compact_log_magic_start{compact_log_magic.substr(0, 4)};
inline constexpr char compact_log_escape_byte{1}; /**< Neither starts nor continues the magic */
static_assert(compact_log_magic_start[0] == CompactLogEntry::Segment &&
                compact_log_magic_start[1] >= CompactLogEntry::FirstMagicByte &&
                compact_log_magic_start[1] < CompactLogEntry::FirstSite &&
                compact_log_magic_start[2] >= CompactLogEntry::FirstMagicByte &&
                compact_log_magic_start[2] < CompactLogEntry::FirstSite &&
                compact_log_magic_start[3] >= CompactLogEntry::FirstMagicByte &&
                compact_log_magic_start[3] < CompactLogEntry::FirstSite,
              "Two entries can have the magic where they meet");

inline constexpr uint8_t compact_log_version{1};
inline constexpr size_t compact_segment_header_size{compact_log_magic.size() + 1 + (2 * sizeof(uint64_t))};
inline constexpr size_t max_compact_segment_size{8 * 1024 * 1024};

/**
 * The sink stores the message of a statement with more. An argument has 4 bits in the signature of
 * a statement, which also has their number
 */
inline constexpr int max_compact_args{15};

struct CompactDecimal
{
  uint8_t exponent;
  uint8_t size; /**< bytes of the integer */
};

inline constexpr CompactDecimal compact_decimals[7]{{2, 2}, {2, 3}, {2, 4}, {3, 3},
                                                    {3, 4}, {5, 3}, {5, 4}};
static_assert(compact_decimals[0].exponent == 2 && compact_decimals[3].exponent == 3 &&
                compact_decimals[5].exponent == 5,
              "CompactArgWriter::write_decimal() has these positions");

/**
 * @return a power of ten. It is read as volatile, so that a build with -ffast-math cannot replace
 * a division by it with a multiplication, which rounds differently
 */
QUILL_NODISCARD inline double compact_decimal_scale(uint8_t exponent) noexcept
{
  static constexpr double scales[6]{1e0, 1e1, 1e2, 1e3, 1e4, 1e5};
  return static_cast<double const volatile*>(scales)[exponent];
}

/** @return the end of the varint, at most 10 bytes after `out`. It can write a byte past the end */
QUILL_ATTRIBUTE_HOT inline char* put_varint(char* out, uint64_t value) noexcept
{
  if (QUILL_LIKELY(value < 0x4000u))
  {
    // Without a branch between one and two bytes, which is hard to predict for the site and the time
    auto const has_second_byte = static_cast<uint32_t>(value >= 0x80u);
    out[0] = static_cast<char>(static_cast<unsigned char>(value | (has_second_byte << 7u)));
    out[1] = static_cast<char>(static_cast<unsigned char>(value >> 7u));
    return out + 1 + has_second_byte;
  }

  while (value >= 0x80u)
  {
    *out++ = static_cast<char>(static_cast<unsigned char>(value | 0x80u));
    value >>= 7u;
  }

  *out++ = static_cast<char>(static_cast<unsigned char>(value));
  return out;
}

/**
 * Converts a number to its bytes in the file, and back: they are little endian on every machine
 */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint64_t to_little_endian(uint64_t value) noexcept
{
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
  return __builtin_bswap64(value);
#else
  return value;
#endif
}

/**
 * The zero bytes after the encoded arguments of a record, which are not in the file. Writing an
 * argument also uses some of this room past its end
 */
inline constexpr size_t compact_args_padding{32};

/**
 * Copies the arguments of a record and looks for the magic. Reading them back from the record, just
 * after its other bytes were written, would wait for the writes to complete
 * @param out room for the arguments and compact_args_padding bytes
 * @param data the arguments, followed by compact_args_padding initialized bytes
 * @return true if they have the last two bytes of compact_log_magic_start, so that the record can
 * have all of it
 */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline bool copy_compact_args(char* out, char const* data, size_t size) noexcept
{
  constexpr uint64_t third_byte{byte_ones * static_cast<unsigned char>(compact_log_magic_start[2])};
  constexpr uint64_t fourth_byte{byte_ones * static_cast<unsigned char>(compact_log_magic_start[3])};
  uint64_t found{0};
  size_t position{0};

  // Most are shorter than the padding: the same number of steps for all of them avoids branch
  // mispredictions
  do
  {
    for (size_t i = 0; i < compact_args_padding; i += sizeof(uint64_t))
    {
      char const* const bytes = data + position + i;
      uint64_t const word = (load_unaligned<uint64_t>(bytes) ^ third_byte) |
        (load_unaligned<uint64_t>(bytes + 1) ^ fourth_byte);
      found |= (word - byte_ones) & ~word & byte_high_bits;
    }

    std::memcpy(out + position, data + position, compact_args_padding);
    position += compact_args_padding;
  } while (position < size);

  return found != 0;
}

/** @return the bytes that CompactLogEntry::Escaped has for an entry */
QUILL_NODISCARD inline std::string escape_compact_entry(std::string_view entry)
{
  std::string escaped;
  size_t position = entry.find(compact_log_magic_start);

  while (position != std::string_view::npos)
  {
    escaped.append(entry.substr(0, position + compact_log_magic_start.size()));
    escaped.push_back(compact_log_escape_byte);
    entry.remove_prefix(position + compact_log_magic_start.size());
    position = entry.find(compact_log_magic_start);
  }

  escaped.append(entry);
  return escaped;
}

/** @return the entry that has these bytes in CompactLogEntry::Escaped */
QUILL_NODISCARD inline std::string unescape_compact_entry(std::string_view escaped)
{
  std::string entry;
  size_t position = escaped.find(compact_log_magic_start);

  while (position != std::string_view::npos)
  {
    entry.append(escaped.substr(0, position + compact_log_magic_start.size()));
    escaped.remove_prefix((std::min)(escaped.size(), position + compact_log_magic_start.size() + 1));
    position = escaped.find(compact_log_magic_start);
  }

  entry.append(escaped);
  return entry;
}

QUILL_NODISCARD inline uint64_t zigzag_encode(int64_t value) noexcept
{
  return (static_cast<uint64_t>(value) << 1u) ^ (value < 0 ? ~uint64_t{0} : uint64_t{0});
}

QUILL_NODISCARD inline int64_t zigzag_decode(uint64_t value) noexcept
{
  return static_cast<int64_t>((value >> 1u) ^ (0u - (value & 1u)));
}

/** @return the number of bytes up to the highest one that is not zero */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint32_t count_low_bytes(uint64_t value) noexcept
{
  // The lowest bit does not change the result, except for 0
#if defined(_MSC_VER) && !defined(__clang__)
  unsigned long highest_bit;
  _BitScanReverse64(&highest_bit, value | 1u);
  uint32_t const size = (static_cast<uint32_t>(highest_bit) / 8u) + 1u;
#else
  uint32_t const size = 8u - (static_cast<uint32_t>(__builtin_clzll(value | 1u)) / 8u);
#endif
  return (value == 0) ? 0u : size;
}

/** @return the number of bytes down to the lowest one that is not zero */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint32_t count_high_bytes(uint64_t value) noexcept
{
  constexpr uint64_t highest_bit{uint64_t{1} << 63u};

#if defined(_MSC_VER) && !defined(__clang__)
  unsigned long lowest_bit;
  _BitScanForward64(&lowest_bit, value | highest_bit);
  uint32_t const size = 8u - (static_cast<uint32_t>(lowest_bit) / 8u);
#else
  uint32_t const size = 8u - (static_cast<uint32_t>(__builtin_ctzll(value | highest_bit)) / 8u);
#endif
  return (value == 0) ? 0u : size;
}

/** Writes the bytes of an argument, and returns its 4 bits */
struct CompactArgWriter
{
  /** The most bytes of an argument that write_long_string() does not write */
  static constexpr size_t max_size{14};

  QUILL_NODISCARD uint32_t write_integer(uint64_t value) noexcept
  {
    if (value - 1u < 7u)
    {
      return static_cast<uint32_t>(value) + 8u;
    }

    uint32_t const size = count_low_bytes(value);
    uint64_t const file_value = to_little_endian(value);
    std::memcpy(out, &file_value, sizeof(file_value));
    out += size;
    return size;
  }

  /** Not a string view: MSVC passes it in memory when it does not inline the function */
  QUILL_NODISCARD uint32_t write_string(char const* text, size_t size)
  {
    if (size > 14)
    {
      return write_long_string({text, size});
    }

    if (size >= 8)
    {
      std::memcpy(out, text, 8);
      std::memcpy(out + size - 8, text + size - 8, 8);
    }
    else if (size >= 4)
    {
      std::memcpy(out, text, 4);
      std::memcpy(out + size - 4, text + size - 4, 4);
    }
    else
    {
      for (size_t i = 0; i < size; ++i)
      {
        out[i] = text[i];
      }
    }

    out += size;
    return static_cast<uint32_t>(size);
  }

  QUILL_NODISCARD QUILL_NOINLINE uint32_t write_long_string(std::string_view text)
  {
    // The buffer was reserved for the other arguments only
    auto const used = static_cast<size_t>(out - buffer.data());
    buffer.try_resize(used);
    buffer.try_reserve(used + text.size() + (max_compact_args * max_size) + compact_args_padding);

    out = put_varint(buffer.data() + used, text.size());
    std::memcpy(out, text.data(), text.size());
    out += text.size();
    return 15u;
  }

  QUILL_NODISCARD uint32_t write_double(double value) noexcept
  {
    uint64_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    uint32_t const size = count_high_bytes(bits);

    // A value such as 101.37 has no short binary form, but a short decimal one
    if (size > 3 && std::fabs(value) < 2e7)
    {
      uint32_t const code = write_decimal(value, bits, size);
      if (code != 0)
      {
        return code;
      }
    }

    uint64_t const highest_bytes = to_little_endian((size == 0) ? 0u : (bits >> (64u - (8u * size))));
    std::memcpy(out, &highest_bytes, sizeof(highest_bytes));
    out += size;
    return size;
  }

  /** @return 0 if the value is not a decimal that is shorter than `size` bytes */
  QUILL_NODISCARD uint32_t write_decimal(double value, uint64_t bits, uint32_t size) noexcept
  {
    // A decimal with fewer than 5 digits after the point is one with zeros at the end
    double const scale = compact_decimal_scale(5);
    auto integer = static_cast<int64_t>((value * scale) + (value < 0 ? -0.5 : 0.5));
    double const decoded = static_cast<double>(integer) / scale;

    uint64_t decoded_bits;
    std::memcpy(&decoded_bits, &decoded, sizeof(decoded_bits));

    if (decoded_bits != bits)
    {
      return 0;
    }

    // The first one in compact_decimals with the lowest exponent
    uint32_t index{5};

    if (integer % 1000 == 0)
    {
      index = 0;
      integer /= 1000;
    }
    else if (integer % 100 == 0)
    {
      index = 3;
      integer /= 100;
    }

    uint64_t const encoded = zigzag_encode(integer);
    uint32_t const min_size = compact_decimals[index].size;
    uint32_t const decimal_size = (std::max)(count_low_bytes(encoded), min_size);

    if (decimal_size > 4 || decimal_size >= size)
    {
      return 0;
    }

    uint64_t const file_value = to_little_endian(encoded);
    std::memcpy(out, &file_value, sizeof(file_value));
    out += decimal_size;
    return 9u + index + (decimal_size - min_size);
  }

  uint32_t operator()(int value) noexcept { return write_integer(zigzag_encode(value)); }
  uint32_t operator()(long long value) noexcept { return write_integer(zigzag_encode(value)); }
  uint32_t operator()(unsigned value) noexcept { return write_integer(value); }
  uint32_t operator()(unsigned long long value) noexcept { return write_integer(value); }
  uint32_t operator()(bool value) noexcept { return static_cast<uint32_t>(value); }
  uint32_t operator()(double value) noexcept { return write_double(value); }
  uint32_t operator()(fmtquill::string_view value)
  {
    return write_string(value.data(), value.size());
  }

  uint32_t operator()(char const* value)
  {
    std::string_view const text{value};
    return write_string(text.data(), text.size());
  }

  uint32_t operator()(char value) noexcept
  {
    *out++ = value;
    return 0;
  }

  uint32_t operator()(float value) noexcept
  {
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));

    uint64_t const file_value = to_little_endian(bits);
    std::memcpy(out, &file_value, sizeof(bits));
    out += sizeof(bits);
    return 0;
  }

  uint32_t operator()(void const* value) noexcept
  {
    return write_integer(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value)));
  }

  /** The other types are formatted first and written as a string */
  template <typename T>
  uint32_t operator()(T) noexcept
  {
    return 0;
  }

  fmtquill::detail::buffer<char>& buffer;
  char* out;
};

/**
 * Encodes the arguments as described above, after 8 bytes with their number and types, 4 bits
 * each, which the sink uses to find the site of the record, and before compact_args_padding zeros
 */
class CompactArgsEncoder final : public ArgsEncoder
{
public:
  /** The number of arguments in the highest bits, and the type of the first one in the lowest */
  using Signature = uint64_t;

  QUILL_NODISCARD bool needs_positional_format(DynamicFormatArgStore const& format_args_store) const noexcept override
  {
    for (int i = 0; i < format_args_store.size(); ++i)
    {
      if (_is_text(_arg_type(format_args_store.data()[i].type())))
      {
        return true;
      }
    }

    return false;
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool encode(fmtquill::detail::buffer<char>& out,
                                                  MacroMetadata const& macro_metadata,
                                                  std::string_view positional_format,
                                                  DynamicFormatArgStore const& format_args_store) override
  {
    int const arg_count = format_args_store.size();
    auto const* const args = format_args_store.data();

    if (QUILL_UNLIKELY(arg_count > max_compact_args))
    {
      return false;
    }

    Signature signature{static_cast<uint64_t>(arg_count) << 60u};
    bool has_text{false};

    for (int i = 0; i < arg_count; ++i)
    {
      CompactArgType const type = _arg_type(args[i].type());
      signature |= static_cast<uint64_t>(type) << (4 * i);
      has_text |= _is_text(type);
    }

    if (QUILL_UNLIKELY(has_text) && !_format_texts(macro_metadata, positional_format, format_args_store))
    {
      return false;
    }

    size_t const begin = out.size();
    size_t const codes_size = static_cast<size_t>(arg_count + 1) / 2;
    out.try_reserve(begin + sizeof(signature) + codes_size +
                    (static_cast<size_t>(arg_count) * CompactArgWriter::max_size) + compact_args_padding);

    CompactArgWriter writer{out, out.data() + begin + sizeof(signature) + codes_size};
    uint64_t codes{0};

    for (int i = 0; i < arg_count; ++i)
    {
      Text const& text = _texts[static_cast<size_t>(i)];
      uint32_t const code = (has_text && text.is_set)
        ? writer.write_string(_text_buffer.data() + text.begin, text.size)
        : args[i].visit([&writer](auto value) { return writer(value); });
      codes |= static_cast<uint64_t>(code) << (4 * i);
    }

    // The buffer can have moved
    char* const data = out.data() + begin;
    std::memcpy(data, &signature, sizeof(signature));

    for (size_t i = 0; i < codes_size; ++i)
    {
      data[sizeof(signature) + i] = static_cast<char>(static_cast<unsigned char>(codes >> (8 * i)));
    }

    std::memset(writer.out, 0, compact_args_padding);
    out.try_resize(static_cast<size_t>(writer.out - out.data()) + compact_args_padding);
    return true;
  }

private:
  struct Text
  {
    size_t begin{0};
    size_t size{0};
    bool is_set{false};
  };

  /** Formats the fields of the arguments that are written as text, with their format specs */
  struct TextFieldHandler : fmtquill::detail::format_handler<char>
  {
    using base_type = fmtquill::detail::format_handler<char>;

    TextFieldHandler(CompactArgsEncoder& encoder_, fmtquill::string_view format, fmtquill::format_args args_)
      : base_type{fmtquill::format_parse_context{format},
                  fmtquill::format_context{fmtquill::appender{encoder_._text_buffer}, args_}},
        encoder(encoder_),
        args(args_)
    {
    }

    void on_text(char const*, char const*) {}

    int on_arg_id()
    {
      int const id = base_type::on_arg_id();
      is_readable &= (id_after_text == 0 || id == id_after_text);
      id_after_text = 0;
      return id;
    }

    using base_type::on_arg_id;

    void on_replacement_field(int id, char const* begin)
    {
      if (_is_text(_arg_type(args.get(id).type())))
      {
        size_t const text_begin = encoder._text_buffer.size();
        base_type::on_replacement_field(id, begin);
        _set_text(id, text_begin);
      }
    }

    char const* on_format_specs(int id, char const* begin, char const* end)
    {
      // Also for the other arguments: a spec with a nested field takes the next argument
      size_t const text_begin = encoder._text_buffer.size();
      char const* const spec_end = base_type::on_format_specs(id, begin, end);

      if (_is_text(_arg_type(args.get(id).type())))
      {
        // A reader does not have the formatter that parsed the spec. It skips the spec up to the
        // first brace, and takes the next argument for the next "{}" field
        std::string_view const spec{begin, static_cast<size_t>(spec_end - begin)};
        is_readable &= (spec.find_first_of("{}") == std::string_view::npos);
        id_after_text = id + 1;
        _set_text(id, text_begin);
      }
      return spec_end;
    }

    void _set_text(int id, size_t text_begin)
    {
      // An argument that is used in two fields can have two texts
      Text& text = encoder._texts[static_cast<size_t>(id)];
      is_readable &= !text.is_set;
      text = Text{text_begin, encoder._text_buffer.size() - text_begin, true};
    }

    CompactArgsEncoder& encoder;
    fmtquill::format_args args;
    int id_after_text{0}; /**< The argument after the last text with a spec, until the next "{}" field */
    bool is_readable{true}; /**< A reader finds the text of each field */
  };

  QUILL_NODISCARD static CompactArgType _arg_type(fmtquill::detail::type type) noexcept
  {
    // In the order of fmtquill::detail::type, from none_type
    static constexpr CompactArgType types[]{CompactArgType::Text,
                                            CompactArgType::SignedInteger,
                                            CompactArgType::UnsignedInteger,
                                            CompactArgType::SignedInteger,
                                            CompactArgType::UnsignedInteger,
                                            CompactArgType::NumberText,
                                            CompactArgType::NumberText,
                                            CompactArgType::Boolean,
                                            CompactArgType::Char,
                                            CompactArgType::Float,
                                            CompactArgType::Double,
                                            CompactArgType::NumberText,
                                            CompactArgType::String,
                                            CompactArgType::String,
                                            CompactArgType::Pointer,
                                            CompactArgType::Text};

    using fmt_type = fmtquill::detail::type;
    static_assert(
      static_cast<int>(fmt_type::int_type) == 1 && static_cast<int>(fmt_type::uint_type) == 2 &&
        static_cast<int>(fmt_type::long_long_type) == 3 && static_cast<int>(fmt_type::ulong_long_type) == 4 &&
        static_cast<int>(fmt_type::int128_type) == 5 && static_cast<int>(fmt_type::uint128_type) == 6 &&
        static_cast<int>(fmt_type::bool_type) == 7 && static_cast<int>(fmt_type::char_type) == 8 &&
        static_cast<int>(fmt_type::float_type) == 9 && static_cast<int>(fmt_type::double_type) == 10 &&
        static_cast<int>(fmt_type::long_double_type) == 11 &&
        static_cast<int>(fmt_type::cstring_type) == 12 && static_cast<int>(fmt_type::string_type) == 13 &&
        static_cast<int>(fmt_type::pointer_type) == 14 && static_cast<int>(fmt_type::custom_type) == 15,
      "The table follows the types of fmt");

    return types[static_cast<size_t>(type)];
  }

  QUILL_NODISCARD static constexpr bool _is_text(CompactArgType type) noexcept
  {
    return type >= CompactArgType::Text;
  }

  /** @return false if a text cannot take the place of its argument */
  QUILL_NODISCARD bool _format_texts(MacroMetadata const& macro_metadata, std::string_view positional_format,
                                     DynamicFormatArgStore const& format_args_store)
  {
    int const arg_count = format_args_store.size();
    auto const* const args = format_args_store.data();

    _text_buffer.clear();
    _texts = {};

    if (!macro_metadata.has_only_empty_fields())
    {
      int const user_arg_count = arg_count - static_cast<int>(macro_metadata.is_rate_limited());
      fmtquill::string_view const format{positional_format.data(), positional_format.size()};
      TextFieldHandler handler{*this, format, fmtquill::format_args{args, user_arg_count}};
      fmtquill::detail::parse_format_string(format, handler);

      if (!handler.is_readable)
      {
        return false;
      }
    }

    // The arguments of "{}" fields, and those that no field uses
    for (int i = 0; i < arg_count; ++i)
    {
      Text& text = _texts[static_cast<size_t>(i)];

      if (!text.is_set && _is_text(_arg_type(args[i].type())))
      {
        size_t const text_begin = _text_buffer.size();
        args[i].visit(fmtquill::detail::default_arg_formatter<char>{fmtquill::appender{_text_buffer}});
        text = Text{text_begin, _text_buffer.size() - text_begin, true};
      }
    }

    return true;
  }

  fmtquill::memory_buffer _text_buffer;
  std::array<Text, max_compact_args> _texts;
};
} // namespace detail

QUILL_END_NAMESPACE
