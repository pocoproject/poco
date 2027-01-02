/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/BackendOptions.h"
#include "quill/backend/CompactLogFormat.h"
#include "quill/backend/MessageFormat.h"
#include "quill/backend/NamedArgsFormat.h"
#include "quill/core/Attributes.h"
#include "quill/core/ByteScan.h"
#include "quill/core/DynamicFormatArgStore.h"
#include "quill/core/Filesystem.h"    // IWYU pragma: export
#include "quill/core/LogLevel.h"      // IWYU pragma: export
#include "quill/core/MacroMetadata.h" // IWYU pragma: export
#include "quill/core/QuillError.h"    // IWYU pragma: export
#include "quill/sinks/LogRecord.h"    // IWYU pragma: export

#include "quill/bundled/fmt/format.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <cstddef>
  #include <cstdint>
  #include <cstdio>
  #include <cstring>
  #include <deque>
  #include <exception>
  #include <functional>
  #include <limits>
  #include <memory>
  #include <string>
  #include <string_view>
  #include <utility>
  #include <vector>
#endif

#if defined(_WIN32)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    #define NOMINMAX
  #endif

  #include <fcntl.h>
  #include <io.h>
  #include <windows.h>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/** An argument that the application has formatted, see CompactArgType::Text */
struct FormattedArg
{
  std::string_view text;
};
} // namespace detail

QUILL_END_NAMESPACE

/** Writes the text whatever the format spec is, as the application has applied the spec already */
template <>
struct fmtquill::formatter<quill::detail::FormattedArg>
{
  constexpr auto parse(format_parse_context& ctx)
  {
    auto it = ctx.begin();

    while (it != ctx.end() && *it != '}')
    {
      ++it;
    }

    return it;
  }

  auto format(quill::detail::FormattedArg const& arg, format_context& ctx) const
  {
    fmtquill::detail::get_container(ctx.out()).append(arg.text.data(), arg.text.data() + arg.text.size());
    return ctx.out();
  }
};

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * Reads the records of a file of CompactFileSink, in the order they were written.
 *
 * Each record is a LogRecord with the message, the named arguments and everything else that a sink
 * receives, except LogRecord::log_statement. Pass it to PatternFormatter::format(), or write it
 * with a sink, e.g. JsonFileSink.
 *
 * The file can have damaged bytes, e.g. after a crash cut the last record of a run short and the
 * next run appended to the file. They are skipped up to the next segment of the file. A new one
 * starts with each run and every 8 MiB.
 *
 * It can be read while it is written: the backend writes complete records when it flushes the sink.
 */
class CompactLogReader
{
public:
  /**
   * @param filename the file
   * @param check_printable_char replaces the characters of the arguments that it rejects with their
   * hex values. The file has the original ones, except in the MDC and in records stored as their
   * message. With the BackendOptions::check_printable_char of the application, the messages are the
   * ones of its text sinks
   * @throws QuillError if the file cannot be opened
   */
  explicit CompactLogReader(fs::path filename,
                            std::function<bool(char)> const& check_printable_char = detail::backend_options_default_check_printable_char)
    : CompactLogReader(check_printable_char)
  {
    _filename = std::move(filename);
    _file = _open_file(_filename);

    if (!_file)
    {
      QUILL_THROW(QuillError{"Could not open the compact log file " + detail::file_sink_path_string(_filename)});
    }

    _first_header = _read_header(*_file);
    _restart(0);
  }

  /**
   * Reads bytes that do not come from a file on disk, e.g. from a pipe, a socket or a compressed
   * file. Pass them to append(). They can be of several files, one after the other, and start in
   * the middle of a file
   * @param check_printable_char as for a file
   */
  explicit CompactLogReader(std::function<bool(char)> const& check_printable_char = detail::backend_options_default_check_printable_char)
    : _checks_printable_chars(static_cast<bool>(check_printable_char))
  {
    if (_checks_printable_chars)
    {
      _printable_chars = detail::make_printable_chars(check_printable_char);
    }
  }

  CompactLogReader(CompactLogReader const&) = delete;
  CompactLogReader& operator=(CompactLogReader const&) = delete;

  /**
   * Adds the next bytes to a reader without a file. Call next() after it until it returns nullptr.
   * They can end anywhere, also inside a record, except inside the header that follows a record
   * that was cut short, as the first bytes of the header would complete that record
   */
  void append(std::string_view bytes) { _appended.append(bytes.data(), bytes.size()); }

  /**
   * @return the next record, or nullptr at the end of the file. The record is valid until the next
   * call. A call after the end returns what was written to the file, or appended, since
   * @throws QuillError if a newer version of Quill wrote the file, or if it cannot be read
   */
  QUILL_NODISCARD LogRecord const* next()
  {
    for (;;)
    {
      if (_is_damaged && !_skip_to_next_segment())
      {
        return nullptr;
      }

      Input input{_data.data() + _position, _data.data() + _data.size()};
      Result const result = _read_entry(input);

      if (result == Result::Incomplete && _next_segment == npos)
      {
        bool const was_at_end = _is_at_end;
        _is_at_end = !_read_more();

        if (_is_at_end && was_at_end)
        {
          return nullptr;
        }
      }
      else if (result == Result::Incomplete || result == Result::Damaged)
      {
        // Also a record that would end after the start of the next segment: it was cut short
        _is_damaged = true;
      }
      else
      {
        _position = static_cast<size_t>(input.position - _data.data());

        if (result == Result::Record)
        {
          return &_record;
        }
      }
    }
  }

  /**
   * Continues from the first segment that starts at `position` in the file or after it, e.g. to
   * read only the last part of a large file
   * @return false if there is none, and next() then returns nullptr. Also for a reader without a
   * file, which it does not change
   */
  bool seek(uint64_t position)
  {
    if (!_file)
    {
      return false;
    }

    _restart(position);
    _is_damaged = true;

    // What comes before the segment is skipped, but not damaged
    bool const is_found = _skip_to_next_segment();
    _skipped_bytes = 0;
    return is_found;
  }

  /**
   * For a program that follows a file while it is written. When next() has returned nullptr and
   * another file has taken the place of the open one, e.g. after a rotation, opens it and
   * continues from its start
   * @return true if it opened another file
   */
  bool reopen_if_replaced()
  {
    if (!_file)
    {
      return false;
    }

    FilePtr file = _open_file(_filename);
    std::string const header = file ? _read_header(*file) : std::string{};

    // The header has the time of its creation. A new file is empty until it has a record
    if (header.empty() || header == _first_header)
    {
      return false;
    }

    // A file that was renamed can have records that were written after next() returned
    if (_read_header(*_file) == _first_header && _read_more())
    {
      return false;
    }

    _file = std::move(file);
    _first_header = header;
    _restart(0);
    return true;
  }

  /**
   * @return the number of damaged bytes that next() has skipped since the file was opened, or since
   * seek(). Also the ones before the first header of bytes that start in the middle of a file
   */
  QUILL_NODISCARD uint64_t skipped_bytes() const noexcept { return _skipped_bytes; }

  /**
   * @return the number of bytes at the end of the file that are not a complete record, after next()
   * has returned nullptr. It is not 0 for a file that was cut short
   */
  QUILL_NODISCARD uint64_t incomplete_bytes() const noexcept { return _data.size() - _position; }

private:
  static constexpr size_t npos{std::string::npos};
  static constexpr size_t read_size{1024 * 1024};

  enum class Result : uint8_t
  {
    Record,
    Definition,
    Incomplete, /**< The entry continues after the bytes that were read from the file */
    Damaged
  };

  /** Reads the values of an entry. After the end of the bytes every value is 0 or empty */
  struct Input
  {
    Input(char const* begin, char const* end_) : position(begin), end(end_) {}

    QUILL_NODISCARD std::string_view bytes(uint64_t size) noexcept
    {
      if (size > static_cast<uint64_t>(end - position))
      {
        is_complete = false;
        position = end;
        return std::string_view{};
      }

      std::string_view const result{position, static_cast<size_t>(size)};
      position += size;
      return result;
    }

    QUILL_NODISCARD uint64_t varint() noexcept
    {
      uint64_t value{0};

      for (uint32_t shift = 0; shift < 64u; shift += 7u)
      {
        auto const byte = static_cast<uint8_t>(fixed(1));
        value |= static_cast<uint64_t>(byte & 0x7Fu) << shift;

        if (byte < 0x80u)
        {
          return value;
        }
      }

      is_valid = false;
      return 0;
    }

    /** @param size 8 at most */
    QUILL_NODISCARD uint64_t fixed(size_t size) noexcept
    {
      uint64_t value{0};
      std::string_view const text = bytes(size);

      if (!text.empty())
      {
        std::memcpy(&value, text.data(), text.size());
      }
      return detail::to_little_endian(value);
    }

    QUILL_NODISCARD std::string_view string() noexcept { return bytes(varint()); }

    /** The integer or the string of an argument with the 4 bits `code` */
    QUILL_NODISCARD uint64_t integer(uint32_t code) noexcept
    {
      return (code > 8u) ? (code - 8u) : fixed(code);
    }

    QUILL_NODISCARD std::string_view string(uint32_t code) noexcept
    {
      return (code == 15u) ? string() : bytes(code);
    }

    char const* position;
    char const* end;
    bool is_complete{true};
    bool is_valid{true};
  };

  struct Site
  {
    std::string types;
    std::string source_location;
    std::string function;
    std::string format;
    std::string tags;
    std::string log_level_description;
    std::string log_level_short_code;
    std::string positional_format; /**< format without the names of the arguments */
    std::vector<std::pair<std::string, std::string>> arg_names;
    MacroMetadata metadata; /**< Refers to the strings above */
    bool has_message{false};
    bool has_string{false}; /**< An argument can have non-printable characters */
  };

  struct Context
  {
    std::string thread_id;
    std::string thread_name;
    std::string process_id;
    std::string logger_name;
    std::string mdc;
    std::vector<std::pair<std::string, std::string>> mdc_fields;
  };

  struct FileCloser
  {
    void operator()(std::FILE* file) const noexcept { (void)std::fclose(file); }
  };

  using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

  /** @return nullptr if the file cannot be opened */
  QUILL_NODISCARD static FilePtr _open_file(fs::path const& filename)
  {
#if defined(_WIN32)
    // The application must be able to rename and remove the file while it is read
    HANDLE const handle = ::CreateFileW(filename.c_str(), GENERIC_READ,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
      return FilePtr{};
    }

    int const file_descriptor = ::_open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_RDONLY | _O_BINARY);
    if (file_descriptor == -1)
    {
      ::CloseHandle(handle);
      return FilePtr{};
    }

    std::FILE* const file = ::_fdopen(file_descriptor, "rb");
    if (!file)
    {
      ::_close(file_descriptor);
    }
    return FilePtr{file};
#else
    return FilePtr{std::fopen(filename.c_str(), "rb")};
#endif
  }

  /** Reads up to `size` bytes at a position of the file */
  QUILL_NODISCARD size_t _read_at(std::FILE& file, uint64_t position, char* out, size_t size) const
  {
#if defined(_WIN32)
    bool const is_moved = ::_fseeki64(&file, static_cast<__int64>(position), SEEK_SET) == 0;
#else
    bool const is_moved = ::fseeko(&file, static_cast<off_t>(position), SEEK_SET) == 0;
#endif

    size_t const bytes_read = is_moved ? std::fread(out, 1, size, &file) : 0;

    if (!is_moved || std::ferror(&file) != 0)
    {
      QUILL_THROW(QuillError{"Could not read the compact log file " + detail::file_sink_path_string(_filename)});
    }

    return bytes_read;
  }

  /** @return the first header of the file, or an empty string if it does not have one yet */
  QUILL_NODISCARD std::string _read_header(std::FILE& file) const
  {
    std::string header(detail::compact_segment_header_size, '\0');
    return (_read_at(file, 0, header.data(), header.size()) == header.size()) ? header : std::string{};
  }

  void _restart(uint64_t position)
  {
    _data.clear();
    _data_begin = position;
    _skipped_bytes = 0;
    _position = 0;
    _next_segment = npos;
    _is_damaged = false;
    _has_segment = false;
    _is_at_end = false;
  }

  /** @return false at the end of the file, or of what was appended */
  bool _read_more()
  {
    // Drop what has been read
    _data.erase(0, _position);
    _data_begin += _position;
    _next_segment = (_next_segment == npos) ? npos : (_next_segment - _position);
    _position = 0;

    size_t const previous_size = _data.size();

    if (_file)
    {
      // More each time, for a record that is larger than what was read
      _data.resize(previous_size + (std::max)(read_size, previous_size));
      size_t const bytes_read = _read_at(*_file, _data_begin + previous_size,
                                         _data.data() + previous_size, _data.size() - previous_size);
      _data.resize(previous_size + bytes_read);
    }
    else
    {
      _data += _appended;
      _appended.clear();
    }

    bool const has_more = _data.size() != previous_size;

    if (has_more && _next_segment == npos)
    {
      // The magic can have started in the previous bytes
      _find_next_segment(previous_size - (std::min)(previous_size, detail::compact_log_magic.size() - 1));
    }

    if (_first_header.empty() && _data_begin == 0 && _data.size() >= detail::compact_segment_header_size)
    {
      _first_header = _data.substr(0, detail::compact_segment_header_size);
    }

    return has_more;
  }

  /** Sets _next_segment to the first header at `begin` or after it. No entry has the magic */
  void _find_next_segment(size_t begin)
  {
    _next_segment = _data.find(detail::compact_log_magic, begin);
  }

  /** @return false if the file has no other segment yet */
  bool _skip_to_next_segment()
  {
    while (_next_segment == npos)
    {
      // Without the last bytes, which can be the first ones of the magic
      size_t const kept_size = (std::min)(_data.size() - _position, detail::compact_log_magic.size() - 1);
      _skip_to(_data.size() - kept_size);

      if (!_read_more())
      {
        return false;
      }
    }

    _skip_to(_next_segment);
    _is_damaged = false;
    return true;
  }

  void _skip_to(size_t position) noexcept
  {
    _skipped_bytes += position - _position;
    _position = position;
  }

  /** @return Result::Definition if all the bytes of the entry that starts at _position are there */
  QUILL_NODISCARD Result _check(Input const& input) const noexcept
  {
    if (!input.is_valid)
    {
      return Result::Damaged;
    }

    if (!input.is_complete)
    {
      return Result::Incomplete;
    }

    if (_next_segment == npos)
    {
      // An entry that was cut short can end in the magic of the next segment, which is only found
      // when all of it was read
      auto const unread_size = static_cast<size_t>(_data.data() + _data.size() - input.position);
      return (!_is_at_end && unread_size < detail::compact_log_magic.size()) ? Result::Incomplete
                                                                             : Result::Definition;
    }

    return (_next_segment > _position && input.position > _data.data() + _next_segment) ? Result::Damaged
                                                                                        : Result::Definition;
  }

  /** Reads the entry at _position. The reader is unchanged unless the entry is complete */
  QUILL_NODISCARD Result _read_entry(Input& input)
  {
    uint64_t entry = input.varint();

    if (entry == detail::CompactLogEntry::Segment)
    {
      return _read_segment(input);
    }

    if (!_has_segment)
    {
      return Result::Damaged;
    }

    if (entry == detail::CompactLogEntry::Site || entry == detail::CompactLogEntry::Context)
    {
      return _read_definition(input, entry == detail::CompactLogEntry::Site);
    }

    if (entry == detail::CompactLogEntry::UseContext)
    {
      return _read_context_id(input);
    }

    if (entry == detail::CompactLogEntry::Escaped)
    {
      return _read_escaped(input);
    }

    if (entry >= detail::CompactLogEntry::FirstReserved && entry < detail::CompactLogEntry::FirstMagicByte)
    {
      // A later version of Quill added it, and the records can be read without it
      (void)input.string();
      return _check(input);
    }

    bool const time_goes_back = entry == detail::CompactLogEntry::TimeGoesBack;
    if (time_goes_back)
    {
      entry = input.varint();
    }

    if (!input.is_complete)
    {
      return Result::Incomplete;
    }

    if (!_context || entry < detail::CompactLogEntry::FirstSite ||
        entry - detail::CompactLogEntry::FirstSite >= _sites.size())
    {
      return Result::Damaged;
    }

    return _read_record(
      input, _sites[static_cast<size_t>(entry - detail::CompactLogEntry::FirstSite)], time_goes_back);
  }

  QUILL_NODISCARD Result _read_definition(Input& input, bool is_site)
  {
    std::string_view const definition = input.string();
    Result const result = _check(input);

    if (result != Result::Definition)
    {
      return result;
    }

    Input fields{definition.data(), definition.data() + definition.size()};
    bool const is_valid = is_site ? _add_site(fields) : _add_context(fields);
    return is_valid ? Result::Definition : Result::Damaged;
  }

  /** Moves the entry to the end of its escaped bytes, where it is read next */
  QUILL_NODISCARD Result _read_escaped(Input& input)
  {
    std::string_view const escaped = input.string();
    Result const result = _check(input);

    if (result == Result::Definition)
    {
      std::string const entry = detail::unescape_compact_entry(escaped);
      input.position -= entry.size();
      std::memcpy(_data.data() + (input.position - _data.data()), entry.data(), entry.size());
    }

    return result;
  }

  QUILL_NODISCARD Result _read_context_id(Input& input)
  {
    uint64_t const context_id = input.varint();
    Result const result = _check(input);

    if (result == Result::Definition)
    {
      if (context_id >= _contexts.size())
      {
        return Result::Damaged;
      }
      _context = &_contexts[static_cast<size_t>(context_id)];
    }

    return result;
  }

  QUILL_NODISCARD Result _read_segment(Input& input)
  {
    // First, as this header can also have been cut short
    _find_next_segment(_position + 1);

    // The first byte of the magic was the entry
    std::string_view const magic = input.bytes(detail::compact_log_magic.size() - 1);
    auto const version = static_cast<uint8_t>(input.fixed(1));
    (void)input.fixed(sizeof(uint64_t)); // the time of its creation, see reopen_if_replaced()
    uint64_t const timestamp = input.fixed(sizeof(uint64_t));
    Result const result = _check(input);

    if (result != Result::Definition)
    {
      return result;
    }

    if (magic != detail::compact_log_magic.substr(1))
    {
      return Result::Damaged;
    }

    if (version != detail::compact_log_version)
    {
      QUILL_THROW(QuillError{"The compact log file " +
                             (_file ? (detail::file_sink_path_string(_filename) + " ") : std::string{}) +
                             "has version " + std::to_string(version) +
                             " of the format, which this version of Quill cannot read"});
    }

    _has_segment = true;
    _sites.clear();
    _contexts.clear();
    _context = nullptr;
    _timestamp = timestamp;
    return Result::Definition;
  }

  /** @return false if the definition is damaged */
  QUILL_NODISCARD bool _add_site(Input& fields)
  {
    auto const log_level = static_cast<uint8_t>(fields.fixed(1));
    auto const flags = static_cast<uint8_t>(fields.fixed(1));
    bool const is_rate_limited = (flags & detail::CompactSiteFlags::RateLimited) != 0;

    Site& site = _sites.emplace_back();
    site.has_message = (flags & detail::CompactSiteFlags::Message) != 0;
    site.types = fields.string();
    site.source_location = fields.string();
    site.function = fields.string();
    site.format = fields.string();
    site.tags = fields.string();
    site.log_level_description = fields.string();
    site.log_level_short_code = fields.string();

    bool is_valid = fields.is_valid && fields.is_complete &&
      log_level <= static_cast<uint8_t>(LogLevel::None) &&
      site.source_location.size() <= (std::numeric_limits<uint16_t>::max)() &&
      (site.has_message || !is_rate_limited || !site.types.empty());

    for (char const byte : site.types)
    {
      auto const type = static_cast<detail::CompactArgType>(byte);
      is_valid &= type <= detail::CompactArgType::NumberText;
      site.has_string |= type == detail::CompactArgType::Char ||
        type == detail::CompactArgType::String || type == detail::CompactArgType::Text;
    }

    site.metadata = MacroMetadata{std::string_view{site.source_location},
                                  site.function.c_str(),
                                  std::string_view{site.format},
                                  site.tags.empty() ? nullptr : site.tags.c_str(),
                                  is_valid ? static_cast<LogLevel>(log_level) : LogLevel::None,
                                  MacroMetadata::Event::Log,
                                  is_rate_limited};

    // The next segment can have another site at the same address
    site.metadata.set_temporary();

    if (site.metadata.has_named_args())
    {
      detail::process_named_args_format_message(site.format, site.positional_format, site.arg_names);
    }
    else
    {
      site.positional_format = site.format;
    }

    return is_valid;
  }

  /** @return false if the definition is damaged */
  QUILL_NODISCARD bool _add_context(Input& fields)
  {
    Context& context = _contexts.emplace_back();
    context.thread_id = fields.string();
    context.thread_name = fields.string();
    context.process_id = fields.string();
    context.logger_name = fields.string();
    context.mdc = fields.string();

    uint64_t const mdc_field_count = fields.varint();
    for (uint64_t i = 0; i < mdc_field_count && fields.is_complete && fields.is_valid; ++i)
    {
      std::string_view const name = fields.string();
      context.mdc_fields.emplace_back(std::string{name}, std::string{fields.string()});
    }

    if (_checks_printable_chars)
    {
      uint64_t unquoted_fields{0};
      detail::sanitize_non_printable_chars(context.mdc, _printable_chars);
      detail::sanitize_named_arg_values(context.mdc_fields, unquoted_fields, _printable_chars);
    }

    _context = &context;
    return fields.is_complete && fields.is_valid;
  }

  QUILL_NODISCARD Result _read_record(Input& input, Site const& site, bool time_goes_back)
  {
    uint64_t const elapsed = input.varint();
    std::string_view message;
    uint64_t unquoted_named_args{0};
    _args.clear();

    if (site.has_message)
    {
      message = input.string();
      _read_named_args(input);
      unquoted_named_args = input.varint();
    }
    else
    {
      std::string_view const codes = input.bytes((site.types.size() + 1) / 2);

      for (size_t i = 0; i < site.types.size() && input.is_complete; ++i)
      {
        auto const pair = static_cast<uint32_t>(static_cast<uint8_t>(codes[i / 2]));
        uint32_t const code = (i % 2 == 0) ? (pair & 0xFu) : (pair >> 4u);
        _read_arg(input, static_cast<detail::CompactArgType>(site.types[i]), code);
      }
    }

    Result const result = _check(input);
    if (result != Result::Definition)
    {
      return result;
    }

    // After a power cut the last bytes of a file can be zeros, and so the end of this record. No
    // entry starts with two of them
    if (input.end - input.position >= 2 &&
        std::string_view{input.position - 1, 3} == std::string_view{"\0\0\0", 3})
    {
      return Result::Damaged;
    }

    _timestamp = time_goes_back ? (_timestamp - elapsed) : (_timestamp + elapsed);
    _message.clear();
    _record.named_args = site.metadata.has_named_args() ? &_named_args : nullptr;
    _record.unquoted_named_args = unquoted_named_args;

    if (site.has_message)
    {
      _message.append(message.data(), message.data() + message.size());

      if (_checks_printable_chars)
      {
        // BackendOptions::check_printable_char can be off in the application
        detail::sanitize_non_printable_chars(_message, _printable_chars);
        detail::sanitize_named_arg_values(_named_args, _record.unquoted_named_args, _printable_chars);
      }
    }
    else
    {
      _format_message(site);
    }

    _record.log_metadata = &site.metadata;
    _record.log_timestamp = _timestamp;
    _record.thread_id = _context->thread_id;
    _record.thread_name = _context->thread_name;
    _record.process_id = _context->process_id;
    _record.logger_name = _context->logger_name;
    _record.log_level = site.metadata.log_level();
    _record.log_level_description = site.log_level_description;
    _record.log_level_short_code = site.log_level_short_code;
    _record.log_message = std::string_view{_message.data(), _message.size()};
    _record.mdc = _context->mdc;
    _record.mdc_fields = _context->mdc_fields.empty() ? nullptr : &_context->mdc_fields;
    return Result::Record;
  }

  void _read_named_args(Input& input)
  {
    uint64_t const named_arg_count = input.varint();
    _named_args.clear();

    for (uint64_t i = 0; i < named_arg_count && input.is_complete && input.is_valid; ++i)
    {
      std::string_view const name = input.string();
      _named_args.emplace_back(std::string{name}, std::string{input.string()});
    }
  }

  void _read_arg(Input& input, detail::CompactArgType type, uint32_t code)
  {
    switch (type)
    {
    case detail::CompactArgType::SignedInteger:
      _args.push_back(static_cast<long long>(detail::zigzag_decode(input.integer(code))));
      break;
    case detail::CompactArgType::UnsignedInteger:
      _args.push_back(static_cast<unsigned long long>(input.integer(code)));
      break;
    case detail::CompactArgType::Boolean:
      _args.push_back(code != 0);
      break;
    case detail::CompactArgType::Char:
      _args.push_back(static_cast<char>(static_cast<unsigned char>(input.fixed(1))));
      break;
    case detail::CompactArgType::Float:
    {
      auto const bits = static_cast<uint32_t>(input.fixed(sizeof(float)));
      float value;
      std::memcpy(&value, &bits, sizeof(value));
      _args.push_back(value);
      break;
    }
    case detail::CompactArgType::Double:
      _args.push_back(_read_double(input, code));
      break;
    case detail::CompactArgType::String:
      _args.push_back(input.string(code));
      break;
    case detail::CompactArgType::Pointer:
      _args.push_back(reinterpret_cast<void const*>(static_cast<uintptr_t>(input.integer(code))));
      break;
    case detail::CompactArgType::Text:
    case detail::CompactArgType::NumberText:
      _args.push_back(detail::FormattedArg{input.string(code)});
      break;
    }
  }

  QUILL_NODISCARD static double _read_double(Input& input, uint32_t code) noexcept
  {
    if (code > 8u)
    {
      detail::CompactDecimal const decimal = detail::compact_decimals[code - 9u];
      return static_cast<double>(detail::zigzag_decode(input.fixed(decimal.size))) /
        detail::compact_decimal_scale(decimal.exponent);
    }

    // A shift by 64 bits is undefined
    uint64_t const bits = (code == 0) ? 0u : (input.fixed(code) << (64u - (8u * code)));
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  }

  /** Builds the message and the named arguments of _record as the backend builds the ones of a text log */
  void _format_message(Site const& site)
  {
    bool const is_rate_limited = site.metadata.is_rate_limited();
    size_t const user_arg_count = site.types.size() - static_cast<size_t>(is_rate_limited);
    bool const checks_printable_chars = _checks_printable_chars && site.has_string;

    if (site.metadata.has_named_args())
    {
      _format_named_args(site, user_arg_count, checks_printable_chars);
    }

    QUILL_TRY
    {
      fmtquill::vformat_to(fmtquill::appender{_message}, site.positional_format,
                           fmtquill::format_args{_args.data(), static_cast<int>(user_arg_count)});

      if (checks_printable_chars)
      {
        detail::sanitize_non_printable_chars(_message, _printable_chars);
      }

      if (is_rate_limited)
      {
        fmtquill::vformat_to(fmtquill::appender{_message}, " ({}x)",
                             fmtquill::format_args{_args.data() + user_arg_count, 1});
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(std::exception const& e)
    {
      std::string const error = detail::make_format_error_message(site.metadata, e.what());
      _message.clear();
      _message.append(error.data(), error.data() + error.size());
    }
#endif
  }

  void _format_named_args(Site const& site, size_t user_arg_count, bool checks_printable_chars)
  {
    detail::set_named_arg_names(_named_args, site.arg_names, user_arg_count, site.metadata.is_rate_limited());

    QUILL_TRY
    {
      detail::format_named_arg_values(site.arg_names, _named_args, _args, user_arg_count, _value_buffer);
      _record.unquoted_named_args = detail::get_unquoted_named_args(
        _named_args, site.arg_names, site.types.size(),
        [&site](size_t i)
        {
          auto const type = static_cast<detail::CompactArgType>(site.types[i]);
          return type != detail::CompactArgType::Char && type != detail::CompactArgType::String &&
            type != detail::CompactArgType::Pointer && type != detail::CompactArgType::Text;
        });
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH(std::exception const&)
    {
      // The message has the error
    }
#endif

    if (checks_printable_chars)
    {
      detail::sanitize_named_arg_values(_named_args, _record.unquoted_named_args, _printable_chars);
    }
  }

  fs::path _filename;
  FilePtr _file;
  std::string _appended;      /**< What append() has added after _data */
  std::string _data;          /**< Bytes of the file from _data_begin on */
  uint64_t _data_begin{0};    /**< Position of _data in the file, or in all that was appended */
  size_t _position{0};        /**< Position in _data of the next entry */
  size_t _next_segment{npos}; /**< Position in _data of the next header */
  uint64_t _skipped_bytes{0};
  uint64_t _timestamp{0};        /**< Of the last record of the segment */
  std::string _first_header;     /**< The first bytes of the file, empty until it has them */
  std::deque<Site> _sites;       /**< Of the segment. The metadata of a site refers to the site */
  std::deque<Context> _contexts; /**< Of the segment */
  Context const* _context{nullptr}; /**< Of the following records */
  LogRecord _record;
  DynamicFormatArgStore _args;
  fmtquill::memory_buffer _message;
  fmtquill::memory_buffer _value_buffer;
  std::vector<std::pair<std::string, std::string>> _named_args;
  detail::PrintableChars _printable_chars;
  bool _checks_printable_chars;
  bool _has_segment{false};
  bool _is_at_end{false};  /**< The last attempt to read more bytes found the end of the file */
  bool _is_damaged{false}; /**< The bytes at _position are skipped up to the next header */
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
