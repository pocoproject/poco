/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/CompactLogFormat.h"
#include "quill/core/Attributes.h"
#include "quill/core/ByteScan.h"
#include "quill/core/Filesystem.h"
#include "quill/core/MacroMetadata.h"
#include "quill/core/QuillError.h"
#include "quill/sinks/FileSink.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <array>
  #include <chrono>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <functional>
  #include <memory>
  #include <string>
  #include <string_view>
  #include <unordered_map>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * CompactFileSink
 *
 * Writes the arguments of each record in binary instead of the formatted message, and each format
 * string, source location, thread and logger once per few megabytes. The file is several times
 * smaller than a text log, and the backend writes it faster as it formats only the arguments that
 * have a formatter of their own, e.g. user-defined types and containers.
 *
 * The file is not text: read it with the program `quill-cat`, or with CompactLogReader. Neither
 * needs the application or its types.
 *
 * Binary records (LOG_BINARY) and metrics are not written. The pattern of the logger does not
 * apply: a reader chooses the pattern.
 *
 * Every file can be read on its own, also one that a rotation started. An existing file is
 * appended to in open mode 'a', also after a crash that cut its last record short.
 */
class CompactFileSink : public FileSink
{
public:
  /**
   * @throws QuillError before the file is opened if the configuration has a file header or no write
   * buffer, or the notifier a before_write callback: a reader would not understand what the header
   * and the callback add to the file, and the sink encodes the records in the buffer
   */
  explicit CompactFileSink(fs::path const& filename, FileSinkConfig const& config = FileSinkConfig{},
                           FileEventNotifier file_event_notifier = FileEventNotifier{}, bool do_fopen = true,
                           std::chrono::system_clock::time_point start_time = std::chrono::system_clock::now())
    : FileSink(filename, config, std::move(file_event_notifier), false, start_time)
  {
    if (!_config.file_header().empty() || _config.write_buffer_size() == 0 || _file_event_notifier.before_write)
    {
      QUILL_THROW(
        QuillError{"CompactFileSink does not support FileSinkConfig::set_file_header(), a write "
                   "buffer size of 0 and FileEventNotifier::before_write"});
    }

    _set_args_encoder(&_args_encoder);

    if (do_fopen && _opens_file())
    {
      open_file(_filename, _config.open_mode());
    }
  }

  ~CompactFileSink() override = default;

  /**
   * @brief Writes the arguments of the record, or its message when it has no encoded arguments
   * @param record the log record
   */
  QUILL_ATTRIBUTE_HOT void write_log(LogRecord const& record) override
  {
    if (QUILL_UNLIKELY(!is_open()) && !_try_reopen_before_write())
    {
      return;
    }

    Payload const payload = _payload(record);
    uint32_t const site_id = _define(record, payload);
    size_t const max_size = _max_record_size(payload) + detail::compact_args_padding;
    size_t const definitions_size = _definitions.size();
    char* const buffer = _reserve_buffered(definitions_size + max_size);

    if (QUILL_UNLIKELY(!buffer))
    {
      _write_with_definitions(record, site_id, payload, max_size);
      return;
    }

    if (definitions_size != 0)
    {
      // Most often the few bytes of another thread
      std::memcpy(buffer, _definitions.data(), definitions_size);
    }

    char* const begin = buffer + definitions_size;
    bool can_have_magic{false};
    auto const size =
      static_cast<size_t>(_put_record(begin, record, site_id, payload, can_have_magic) - begin);

    if (QUILL_UNLIKELY(can_have_magic) && _has_magic(std::string_view{begin, size}))
    {
      _write_with_definitions(record, site_id, payload, max_size);
      return;
    }

    _commit_buffered(definitions_size + size);
    _segment_size += definitions_size + size;
    _last_timestamp = record.log_timestamp;
    _definitions.clear();
  }

  /** @brief Flushes the file, see FileSink::flush_sink() */
  QUILL_ATTRIBUTE_HOT void flush_sink(SinkFlushReason flush_reason) override
  {
    // A library with log statements can be unloaded after its records are flushed, and another one
    // loaded at its address
    ++_flush_count;
    FileSink::flush_sink(flush_reason);
  }

  /** @brief Ignores the record. Another sink of the logger can write the binary records. */
  QUILL_ATTRIBUTE_HOT void write_binary(BinaryRecord const& /* record */) override {}

protected:
  /**
   * An upper bound, as the file that a rotation starts has other definitions, except for the few
   * bytes that an escaped entry adds
   */
  QUILL_NODISCARD size_t estimate_write_size(LogRecord const& record) override
  {
    Payload const payload = _payload(record);
    (void)_define(record, payload);
    return _definitions.size() + _max_record_size(payload);
  }

  /** Binary records are ignored, so they contribute no bytes to size rotation. */
  QUILL_NODISCARD constexpr size_t binary_write_size(BinaryRecord const&) const noexcept
  {
    return 0;
  }

private:
  using Signature = detail::CompactArgsEncoder::Signature;

  /** Of a site whose records have their message. No argument has the type that it has 15 times */
  static constexpr Signature message_signature{~Signature{0}};

  struct Payload
  {
    Signature signature;
    std::string_view bytes; /**< What follows the site and the time, before detail::compact_args_padding bytes */
  };

  /** A log statement that is defined in the segment. The views refer to the key in _sites */
  struct Site
  {
    QUILL_NODISCARD bool matches(LogRecord const& record) const noexcept
    {
      MacroMetadata const& metadata = *record.log_metadata;
      return record.log_level == log_level && record.log_level_description == log_level_description &&
        record.log_level_short_code == log_level_short_code &&
        std::string_view{metadata.message_format(), metadata.message_format_size()} == format &&
        _equals(metadata.source_location(), source_location) &&
        _equals(metadata.caller_function(), function) && _equals(metadata.tags(), tags) &&
        metadata.is_rate_limited() == is_rate_limited;
    }

    QUILL_NODISCARD static bool _equals(char const* c_string, std::string_view text) noexcept
    {
      return c_string
        ? ((std::strncmp(c_string, text.data(), text.size()) == 0) && c_string[text.size()] == '\0')
        : text.empty();
    }

    std::string_view source_location;
    std::string_view function;
    std::string_view format;
    std::string_view tags;
    std::string_view log_level_description; /**< A backend that starts again can have other names */
    std::string_view log_level_short_code;
    uint32_t id{0};
    LogLevel log_level{LogLevel::None};
    bool is_rate_limited{false};
  };

  /** What consecutive records have in common. The views refer to the key in _contexts */
  struct Context
  {
    QUILL_NODISCARD bool matches(LogRecord const& record) const noexcept
    {
      return _equals(record.thread_id, thread_id) && _equals(record.logger_name, logger_name) &&
        _equals(record.thread_name, thread_name) && _equals(record.process_id, process_id) &&
        _equals(record.mdc, mdc) &&
        (record.mdc_fields ? *record.mdc_fields == mdc_fields : mdc_fields.empty());
    }

    /** As ==, without a call: every record compares these short strings */
    QUILL_NODISCARD static bool _equals(std::string_view lhs, std::string_view rhs) noexcept
    {
      size_t const size = lhs.size();

      if (size != rhs.size())
      {
        return false;
      }

      size_t position{0};
      uint64_t difference{0};

      if (size >= sizeof(uint32_t))
      {
        for (; position + sizeof(uint64_t) < size; position += sizeof(uint64_t))
        {
          difference |= detail::load_unaligned<uint64_t>(lhs.data() + position) ^
            detail::load_unaligned<uint64_t>(rhs.data() + position);
        }

        return (difference |
                (detail::load_byte_scan_tail(lhs.data(), size) ^
                 detail::load_byte_scan_tail(rhs.data(), size))) == 0;
      }

      while (position < size && lhs[position] == rhs[position])
      {
        ++position;
      }

      return position == size;
    }

    std::string_view thread_id;
    std::string_view thread_name;
    std::string_view process_id;
    std::string_view logger_name;
    std::string_view mdc;
    std::vector<std::pair<std::string, std::string>> mdc_fields; /**< Different ones can have the same text */
    uint32_t id{0};
  };

  /**
   * The last site found for a log statement. The site of a macro is only compared after a flush.
   * A statement is in the slot of its hash, or in the one next to it when another one has that
   */
  struct SiteSlot
  {
    MacroMetadata const* metadata{nullptr}; /**< null for MacroMetadata::is_temporary() */
    Signature signature{0};
    Site const* site{nullptr};
    uint32_t site_id{0};
    uint32_t flush_count{0};
  };

  static constexpr size_t site_slot_count{4096};
  static constexpr size_t context_slot_count{64};
  static constexpr size_t max_known_contexts{1024}; /**< Then they are forgotten, and defined again when needed */

  QUILL_NODISCARD static size_t _hash(void const* address) noexcept
  {
    // The high bits of the product depend on all the bits of the address
    return static_cast<size_t>(
      (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(address)) * 0x9E3779B97F4A7C15ull) >> 48u);
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT Payload _payload(LogRecord const& record)
  {
    if (QUILL_LIKELY(!record.encoded_args.empty()))
    {
      Signature signature;
      std::memcpy(&signature, record.encoded_args.data(), sizeof(signature));
      return Payload{signature,
                     record.encoded_args.substr(
                       sizeof(signature), record.encoded_args.size() - sizeof(signature) - detail::compact_args_padding)};
    }

    MacroMetadata const& metadata = *record.log_metadata;

    if (metadata.has_no_braces() && !metadata.is_rate_limited() &&
        record.log_message == std::string_view{metadata.message_format(), metadata.message_format_size()})
    {
      return Payload{0, std::string_view{}};
    }

    return _message_payload(record);
  }

  /** For a record whose arguments cannot be encoded, see ArgsEncoder::encode(), or that was changed */
  QUILL_NODISCARD QUILL_NOINLINE Payload _message_payload(LogRecord const& record)
  {
    _message.clear();
    _append_string(_message, record.log_message);

    size_t const named_arg_count = record.named_args ? record.named_args->size() : 0;
    _append_varint(_message, named_arg_count);

    for (size_t i = 0; i < named_arg_count; ++i)
    {
      _append_string(_message, (*record.named_args)[i].first);
      _append_string(_message, (*record.named_args)[i].second);
    }

    _append_varint(_message, record.unquoted_named_args);

    size_t const size = _message.size();
    _message.append(detail::compact_args_padding, '\0');
    return Payload{message_signature, std::string_view{_message.data(), size}};
  }

  /** An entry for a time that goes back, the site, the time and the payload, without its padding */
  QUILL_NODISCARD static size_t _max_record_size(Payload const& payload) noexcept
  {
    return payload.bytes.size() + 16;
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT char* _put_record(char* out, LogRecord const& record, uint32_t site_id,
                                                        Payload const& payload, bool& can_have_magic) const noexcept
  {
    uint64_t elapsed = record.log_timestamp - _last_timestamp;

    if (QUILL_UNLIKELY(record.log_timestamp < _last_timestamp))
    {
      *out++ = static_cast<char>(detail::CompactLogEntry::TimeGoesBack);
      elapsed = _last_timestamp - record.log_timestamp;
    }

    out = detail::put_varint(out, uint64_t{site_id} + detail::CompactLogEntry::FirstSite);
    out = detail::put_varint(out, elapsed);

    if (QUILL_LIKELY(!payload.bytes.empty()))
    {
      // In the bytes before the payload, only a time of 0 is a byte of 0, which can start the magic
      can_have_magic = detail::copy_compact_args(out, payload.bytes.data(), payload.bytes.size());
    }

    return out + payload.bytes.size();
  }

  /** Writes the record after what the segment did not have yet, past a full write buffer or escaped */
  QUILL_NOINLINE void _write_with_definitions(LogRecord const& record, uint32_t site_id,
                                              Payload const& payload, size_t max_size)
  {
    // Unless all of it is written, the next record starts a segment
    _segment_file_state = 0;

    size_t const definitions_size = _definitions.size();
    _definitions.resize(definitions_size + max_size);
    bool can_have_magic{false};
    char const* const end =
      _put_record(_definitions.data() + definitions_size, record, site_id, payload, can_have_magic);
    _definitions.resize(static_cast<size_t>(end - _definitions.data()));
    _escape_last_entry(definitions_size);

    if (_write_buffered(_definitions.data(), _definitions.size()))
    {
      _segment_file_state = _file_state;
      _segment_size += _definitions.size();
      _last_timestamp = record.log_timestamp;
      _definitions.clear();
    }
  }

  /**
   * Finds the site and the context of the record. What the segment does not have yet is appended
   * to _definitions, which is written before the record
   * @return the id of the site
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT uint32_t _define(LogRecord const& record, Payload const& payload)
  {
    bool const has_segment = _segment_file_state == _file_state && _segment_size < detail::max_compact_segment_size;

    if (QUILL_LIKELY(has_segment))
    {
      size_t const index = _hash(record.log_metadata) % site_slot_count;
      SiteSlot const* slot = &_site_slots[index];

      if (QUILL_UNLIKELY(slot->metadata != record.log_metadata))
      {
        slot = &_site_slots[index ^ 1u];
      }

      if (QUILL_LIKELY(slot->metadata == record.log_metadata &&
                       slot->signature == payload.signature && slot->flush_count == _flush_count))
      {
        if (!_context->matches(record))
        {
          _change_context(record);
        }

        return slot->site_id;
      }
    }

    return _define_new(record, payload, has_segment);
  }

  QUILL_NODISCARD QUILL_NOINLINE uint32_t _define_new(LogRecord const& record, Payload const& payload, bool has_segment)
  {
    if (!has_segment)
    {
      _start_segment(record.log_timestamp);
    }

    // After an exception, e.g. of an allocation, the next record starts a segment
    _segment_file_state = 0;

    MacroMetadata const* const metadata = record.log_metadata;
    MacroMetadata const* const slot_metadata = metadata->is_temporary() ? nullptr : metadata;
    size_t index = (metadata->is_temporary() ? _hash_strings(*metadata) : _hash(metadata)) % site_slot_count;

    // Two statements that share a slot would replace each other for every record
    if (_site_slots[index].site && _site_slots[index].metadata != slot_metadata)
    {
      index ^= 1u;
    }

    SiteSlot& slot = _site_slots[index];

    if (!slot.site || slot.signature != payload.signature || !slot.site->matches(record))
    {
      slot.site = &_find_site(record, payload.signature);
      slot.site_id = slot.site->id;
      slot.signature = payload.signature;
    }
    slot.metadata = slot_metadata;
    slot.flush_count = _flush_count;

    if (!_context || !_context->matches(record))
    {
      _use_context(record);
    }

    _segment_file_state = _file_state;
    return slot.site_id;
  }

  QUILL_NODISCARD static size_t _hash_strings(MacroMetadata const& metadata) noexcept
  {
    std::string_view const format{metadata.message_format(), metadata.message_format_size()};
    return std::hash<std::string_view>{}(format) ^
      (std::hash<std::string_view>{}(std::string_view{metadata.line()}) * 31u);
  }

  void _start_segment(uint64_t timestamp)
  {
    _segment_file_state = 0;
    _site_slots.reset();
    _site_slots = std::make_unique<SiteSlot[]>(site_slot_count);
    _context_slots = {};
    _context = nullptr;
    _sites.clear();
    _contexts.clear();
    _context_count = 0;

    auto const creation_time = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::system_clock::now().time_since_epoch());

    _definitions.assign(detail::compact_log_magic);
    _definitions.push_back(static_cast<char>(detail::compact_log_version));
    _append_fixed(_definitions, static_cast<uint64_t>(creation_time.count()));
    _append_fixed(_definitions, timestamp);
    _last_timestamp = timestamp;
    _segment_size = 0;
  }

  QUILL_NODISCARD Site const& _find_site(LogRecord const& record, Signature signature)
  {
    MacroMetadata const& metadata = *record.log_metadata;
    bool const has_message = signature == message_signature;

    uint32_t flags{0};

    if (metadata.is_rate_limited())
    {
      flags |= detail::CompactSiteFlags::RateLimited;
    }

    if (has_message)
    {
      flags |= detail::CompactSiteFlags::Message;
    }

    std::string types;
    for (Signature i = 0; !has_message && i < (signature >> 60u); ++i)
    {
      types.push_back(static_cast<char>((signature >> (4u * i)) & 0xFu));
    }

    _key.clear();
    _key.push_back(static_cast<char>(record.log_level));
    _key.push_back(static_cast<char>(flags));

    std::array<size_t, 6> positions{};
    std::array<std::string_view, 6> const texts{
      _view(metadata.source_location()),
      _view(metadata.caller_function()),
      std::string_view{metadata.message_format(), metadata.message_format_size()},
      _view(metadata.tags()),
      record.log_level_description,
      record.log_level_short_code};

    _append_string(_key, types);
    for (size_t i = 0; i < texts.size(); ++i)
    {
      positions[i] = _append_string(_key, texts[i]);
    }

    auto const [entry, is_new] = _sites.try_emplace(_key);

    if (is_new)
    {
      std::string_view const key{entry->first};
      Site& site = entry->second;
      site.source_location = key.substr(positions[0], texts[0].size());
      site.function = key.substr(positions[1], texts[1].size());
      site.format = key.substr(positions[2], texts[2].size());
      site.tags = key.substr(positions[3], texts[3].size());
      site.log_level_description = key.substr(positions[4], texts[4].size());
      site.log_level_short_code = key.substr(positions[5], texts[5].size());
      site.id = static_cast<uint32_t>(_sites.size() - 1);
      site.log_level = record.log_level;
      site.is_rate_limited = metadata.is_rate_limited();
      _append_definition(detail::CompactLogEntry::Site, key);
    }

    return entry->second;
  }

  /** For a known site, as when several threads log at the same time */
  QUILL_NOINLINE void _change_context(LogRecord const& record)
  {
    // After an exception, e.g. of an allocation, the next record starts a segment
    _segment_file_state = 0;
    _use_context(record);
    _segment_file_state = _file_state;
  }

  /** Makes the context of the record the current one, which the following records are of */
  void _use_context(LogRecord const& record)
  {
    Context const*& context =
      _context_slots[(_hash(record.thread_id.data()) ^ _hash(record.logger_name.data())) % context_slot_count];

    bool is_new{false};
    if (!context || !context->matches(record))
    {
      context = &_find_context(record, is_new);
    }

    _context = context;

    if (!is_new)
    {
      _append_varint(_definitions, detail::CompactLogEntry::UseContext);
      _append_varint(_definitions, _context->id);
    }
  }

  QUILL_NODISCARD Context const& _find_context(LogRecord const& record, bool& is_new)
  {
    _key.clear();

    std::array<size_t, 5> positions{};
    std::array<std::string_view, 5> const texts{record.thread_id, record.thread_name,
                                                record.process_id, record.logger_name, record.mdc};

    for (size_t i = 0; i < texts.size(); ++i)
    {
      positions[i] = _append_string(_key, texts[i]);
    }

    size_t const mdc_field_count = record.mdc_fields ? record.mdc_fields->size() : 0;
    _append_varint(_key, mdc_field_count);
    for (size_t i = 0; i < mdc_field_count; ++i)
    {
      _append_string(_key, (*record.mdc_fields)[i].first);
      _append_string(_key, (*record.mdc_fields)[i].second);
    }

    if (_contexts.size() == max_known_contexts)
    {
      // An MDC with a value for each request has new contexts all the time
      _contexts.clear();
      _context_slots = {};
    }

    auto const inserted = _contexts.try_emplace(_key);
    Context& context = inserted.first->second;
    is_new = inserted.second;

    if (is_new)
    {
      if (record.mdc_fields)
      {
        context.mdc_fields = *record.mdc_fields;
      }

      std::string_view const key{inserted.first->first};
      context.thread_id = key.substr(positions[0], texts[0].size());
      context.thread_name = key.substr(positions[1], texts[1].size());
      context.process_id = key.substr(positions[2], texts[2].size());
      context.logger_name = key.substr(positions[3], texts[3].size());
      context.mdc = key.substr(positions[4], texts[4].size());
      context.id = _context_count++;
      _append_definition(detail::CompactLogEntry::Context, key);
    }

    return context;
  }

  void _append_definition(uint8_t entry, std::string_view definition)
  {
    size_t const begin = _definitions.size();
    _append_varint(_definitions, entry);
    _append_string(_definitions, definition);
    _escape_last_entry(begin);
  }

  /** Replaces the entry at `begin`, the last one of _definitions, if it has to be escaped */
  void _escape_last_entry(size_t begin)
  {
    std::string_view const entry = std::string_view{_definitions}.substr(begin);

    if (QUILL_UNLIKELY(_has_magic(entry)))
    {
      std::string const escaped = detail::escape_compact_entry(entry);
      _definitions.resize(begin);
      _append_varint(_definitions, detail::CompactLogEntry::Escaped);
      _append_string(_definitions, escaped);
    }
  }

  QUILL_NODISCARD static bool _has_magic(std::string_view entry) noexcept
  {
    return entry.find(detail::compact_log_magic_start) != std::string_view::npos;
  }

  /** @return the position of the text in `out` */
  static size_t _append_string(std::string& out, std::string_view text)
  {
    _append_varint(out, text.size());
    size_t const position = out.size();
    out.append(text);
    return position;
  }

  static void _append_fixed(std::string& out, uint64_t value)
  {
    uint64_t const file_value = detail::to_little_endian(value);
    char buffer[sizeof(file_value)];
    std::memcpy(buffer, &file_value, sizeof(file_value));
    out.append(buffer, sizeof(buffer));
  }

  static void _append_varint(std::string& out, uint64_t value)
  {
    char buffer[10];
    out.append(buffer, static_cast<size_t>(detail::put_varint(buffer, value) - buffer));
  }

  QUILL_NODISCARD static std::string_view _view(char const* c_string) noexcept
  {
    return c_string ? std::string_view{c_string} : std::string_view{};
  }

  uint64_t _last_timestamp{0};
  uint64_t _segment_size{0};
  uint32_t _flush_count{0};
  uint32_t _context_count{0};       /**< Of the segment, also those that _contexts no longer has */
  uint64_t _segment_file_state{0};  /**< The value of _file_state for the segment, 0 without one */
  Context const* _context{nullptr}; /**< The context of the last record */
  std::string _definitions;         /**< Written before the next record */
  std::unique_ptr<SiteSlot[]> _site_slots;
  std::array<Context const*, context_slot_count> _context_slots{}; /**< The last one of a thread and a logger */
  std::unordered_map<std::string, Site> _sites;
  std::unordered_map<std::string, Context> _contexts;
  std::string _key;
  std::string _message; /**< See _message_payload() */
  detail::CompactArgsEncoder _args_encoder;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
