/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/MessageArena.h"
#include "quill/backend/TransitEvent.h"
#include "quill/bundled/fmt/format.h"
#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h"
#include "quill/core/MacroMetadata.h"
#include "quill/core/MathUtilities.h"

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <string_view>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{

class TransitEventBuffer
{
public:
  /** The formatted messages are stored in blocks of this many bytes */
  static constexpr size_t message_block_capacity{32u * 1024u};

  explicit TransitEventBuffer(size_t initial_capacity)
    : _initial_capacity(next_power_of_two(initial_capacity)), _mask(_initial_capacity - 1u), _storage(_initial_capacity)
  {
  }

  TransitEventBuffer(TransitEventBuffer const&) = delete;
  TransitEventBuffer& operator=(TransitEventBuffer const&) = delete;

  // Move constructor
  TransitEventBuffer(TransitEventBuffer&& other) noexcept
    : _initial_capacity(other._initial_capacity),
      _mask(other._mask),
      _reader_pos(other._reader_pos),
      _writer_pos(other._writer_pos),
      _shrink_requested(other._shrink_requested),
      _back_has_static_source_location(other._back_has_static_source_location),
      _storage(std::move(other._storage)),
      _static_metadata(std::move(other._static_metadata)),
      _message_arena(std::move(other._message_arena)),
      _source_location_arena(std::move(other._source_location_arena)),
      _popped_events_before_reset(other._popped_events_before_reset)
  {
    other._mask = 0;
    other._reader_pos = 0;
    other._writer_pos = 0;
    other._shrink_requested = false;
    other._back_has_static_source_location = false;
  }

  // Move assignment operator
  TransitEventBuffer& operator=(TransitEventBuffer&& other) noexcept
  {
    if (this != &other)
    {
      _initial_capacity = other._initial_capacity;
      _storage = std::move(other._storage);
      _static_metadata = std::move(other._static_metadata);
      _message_arena = std::move(other._message_arena);
      _source_location_arena = std::move(other._source_location_arena);
      _mask = other._mask;
      _reader_pos = other._reader_pos;
      _writer_pos = other._writer_pos;
      _popped_events_before_reset = other._popped_events_before_reset;
      _shrink_requested = other._shrink_requested;
      _back_has_static_source_location = other._back_has_static_source_location;

      other._mask = 0;
      other._reader_pos = 0;
      other._writer_pos = 0;
      other._shrink_requested = false;
      other._back_has_static_source_location = false;
    }
    return *this;
  }

  /** @return the oldest event. The buffer must not be empty */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT TransitEvent* front() noexcept
  {
    QUILL_ASSERT(!empty(), "TransitEventBuffer::front() called on an empty buffer");
    return &_storage[_reader_pos & _mask];
  }

  /** @return the event that follows front(), or nullptr when there is none */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT TransitEvent const* after_front() const noexcept
  {
    if (size() < 2)
    {
      return nullptr;
    }
    return &_storage[(_reader_pos + 1) & _mask];
  }

  /** Removes front() and releases its formatted message */
  QUILL_ATTRIBUTE_HOT void pop_front() noexcept
  {
    _message_arena.pop_front();

    if (QUILL_UNLIKELY(!_static_metadata.empty()))
    {
      _pop_front_static_metadata();
    }

    ++_reader_pos;
  }

  /**
   * Expands the buffer when full, so it can throw on allocation failure
   * @return the event that push_back() adds. Its formatted message is written to back_message()
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT TransitEvent* back()
  {
    if (capacity() == size())
    {
      // Buffer is full, need to expand
      _grow();
    }

    // The event starts without a message, also when the previous one was written and not added
    _message_arena.begin_message();
    _back_has_static_source_location = false;

    return &_storage[_writer_pos & _mask];
  }

  /**
   * Sets the metadata of back() for a macro-free call whose format string is a literal. It refers
   * to the strings of the call, and the facts that were found about them at compile time are used
   * to build the source location without measuring or scanning a string. The metadata and the
   * source location are stored by the buffer in the order of the events, as the formatted messages
   * are. Keep them there, without an allocation per record: formatting reads them for each record,
   * and in the runtime metadata of the event's slot, allocated apart from the other slots, they
   * were a cache miss per record
   */
  QUILL_ATTRIBUTE_HOT void set_back_static_runtime_metadata(StaticRuntimeMetadata const& metadata, LogLevel log_level)
  {
    if (QUILL_UNLIKELY(_static_metadata.empty()))
    {
      _static_metadata.resize(_storage.size());
    }

    uint32_t const line = metadata.line();
    uint16_t const file_len = metadata.file_len();
    uint16_t colon_separator_pos{0};
    uint16_t file_name_pos{0};
    fmtquill::detail::buffer<char>& source_location = _source_location_arena.begin_message();

    // As for a copied format string, a call without file info has no source location
    if ((file_len == 0) && (line == 0))
    {
      source_location.try_resize(1u);
    }
    else
    {
      int const line_digits = fmtquill::detail::count_digits(line);

      source_location.try_resize(static_cast<size_t>(file_len) + 1u + static_cast<size_t>(line_digits) + 1u);
      char* const data = source_location.data();
      std::memcpy(data, metadata.file, file_len);
      data[file_len] = ':';
      fmtquill::detail::format_decimal<char>(data + file_len + 1u, line, line_digits);

      colon_separator_pos = file_len;
      file_name_pos = metadata.file_name_pos();
    }

    // A C string, as MacroMetadata::source_location() returns it
    source_location.data()[source_location.size() - 1u] = '\0';

    size_t const index = _writer_pos & _mask;
    _static_metadata[index] = MacroMetadata{source_location.data(),
                                            colon_separator_pos,
                                            file_name_pos,
                                            metadata.function ? metadata.function : "",
                                            metadata.fmt,
                                            metadata.fmt_len(),
                                            metadata.format_flags(),
                                            nullptr,
                                            log_level,
                                            MacroMetadata::Event::Log};
    _static_metadata[index].set_temporary();
    _storage[index].macro_metadata = &_static_metadata[index];
    _back_has_static_source_location = true;
  }

  /**
   * @return the buffer that the formatted message of back() is written to. It is empty after
   * back(), and the message is stored after the messages of the events that are already buffered
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT fmtquill::detail::buffer<char>& back_message() noexcept
  {
    return _message_arena.message();
  }

  /**
   * @return the event written to the current slot by back(), before push_back(). An MDC update
   * leaves its timestamp and logger here without adding an event to the buffer.
   */
  QUILL_NODISCARD TransitEvent const& uncommitted_event() const noexcept
  {
    return _storage[_writer_pos & _mask];
  }

  /** Borrow the message from the static metadata. Commit an empty message for pop_front(). */
  QUILL_ATTRIBUTE_HOT void push_back_literal() noexcept
  {
    TransitEvent& event = _storage[_writer_pos & _mask];
    MacroMetadata const& metadata = *event.macro_metadata;
    (void)_message_arena.commit_message();
    event.formatted_msg = std::string_view{metadata.message_format(), metadata.message_format_size()};
    ++_writer_pos;
  }

  /** Adds back() to the buffer, with the formatted message that was written to back_message() */
  QUILL_ATTRIBUTE_HOT void push_back() noexcept
  {
    _storage[_writer_pos & _mask].formatted_msg = _message_arena.commit_message();

    if (QUILL_UNLIKELY(_back_has_static_source_location))
    {
      // back() clears the flag for the next event
      (void)_source_location_arena.commit_message();
    }

    ++_writer_pos;
  }

  /**
   * @return true if the buffer stores the metadata of front(), see
   * set_back_static_runtime_metadata(). A copy of the event that outlives it, e.g. in the
   * backtrace, needs copies of its strings, see TransitEvent::copy_to(). The buffer must not be
   * empty
   */
  QUILL_NODISCARD bool stores_front_metadata() const noexcept
  {
    return !_static_metadata.empty() && _stores_metadata(_reader_pos & _mask);
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT size_t size() const noexcept
  {
    return _writer_pos - _reader_pos;
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT size_t capacity() const noexcept { return _storage.size(); }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool empty() const noexcept
  {
    return _reader_pos == _writer_pos;
  }

  /** @return how many events pop_front() removed, a count that wraps around */
  QUILL_NODISCARD size_t popped_events() const noexcept
  {
    return _popped_events_before_reset + _reader_pos;
  }

  void request_shrink() noexcept { _shrink_requested = true; }

  void try_shrink()
  {
    // we only shrink empty buffers
    if (_shrink_requested && empty())
    {
      if (capacity() > _initial_capacity)
      {
        _storage = std::vector<TransitEvent>(_initial_capacity);
        _mask = _initial_capacity - 1;
        _popped_events_before_reset += _reader_pos;
        _writer_pos = 0;
        _reader_pos = 0;
      }

      if (!_static_metadata.empty())
      {
        _static_metadata.clear();
        _static_metadata.shrink_to_fit();
      }

      _message_arena.reset();
      _source_location_arena.reset();
      _back_has_static_source_location = false;
      _shrink_requested = false;
    }
  }

private:
  /** Whether the buffer stores the metadata of slot index. _static_metadata must not be empty */
  QUILL_NODISCARD bool _stores_metadata(size_t index) const noexcept
  {
    return _storage[index].macro_metadata == &_static_metadata[index];
  }

  QUILL_NOINLINE void _pop_front_static_metadata() noexcept
  {
    if (_stores_metadata(_reader_pos & _mask))
    {
      _source_location_arena.pop_front();
    }
  }

  void _grow()
  {
    size_t const new_capacity = capacity() * 2;
    size_t const current_size = size();

    // Perform all allocations before moving any existing event, so an allocation failure leaves
    // the already-cached events intact.
    std::vector<TransitEvent> new_storage;
    new_storage.reserve(new_capacity);

    std::vector<MacroMetadata> new_static_metadata;
    bool const has_static_metadata = !_static_metadata.empty();
    if (has_static_metadata)
    {
      new_static_metadata.resize(new_capacity);
    }

    // Move-construct the existing elements into the new storage instead of default-constructing
    // every slot and move-assigning over it. Since the buffer is full, this moves all the previous
    // TransitEvents, preserving their order. The reader position and mask are used to handle the
    // circular buffer's wraparound.
    for (size_t i = 0; i < current_size; ++i)
    {
      size_t const old_idx = (_reader_pos + i) & _mask;
      bool const uses_pooled_meta = has_static_metadata && _stores_metadata(old_idx);

      new_storage.emplace_back(std::move(_storage[old_idx]));

      if (uses_pooled_meta)
      {
        new_static_metadata[i] = _static_metadata[old_idx];
        new_storage[i].macro_metadata = &new_static_metadata[i];
      }
    }

    // Only the new tail slots are default-constructed, which does not allocate
    new_storage.resize(new_capacity);

    _storage = std::move(new_storage);
    if (has_static_metadata)
    {
      _static_metadata = std::move(new_static_metadata);
    }
    _mask = new_capacity - 1;
    _popped_events_before_reset += _reader_pos;
    _writer_pos = current_size;
    _reader_pos = 0;
  }

  size_t _initial_capacity;
  size_t _mask;
  size_t _reader_pos{0};
  size_t _writer_pos{0};
  bool _shrink_requested{false};
  bool _back_has_static_source_location{false};

  // _storage is used as a fixed-size array of ring capacity elements (always a power of two,
  // with _mask being capacity - 1). It is never resized in place; expansion and shrinking
  // replace it with a new vector
  std::vector<TransitEvent> _storage;

  // Lazily allocated parallel MacroMetadata ring for LogWithStaticRuntimeMetadata events
  std::vector<MacroMetadata> _static_metadata;

  /** The formatted messages of the buffered events, in the order of the events */
  MessageArena _message_arena{message_block_capacity};

  /** Contiguous storage for formatted "file:line\0" strings of pooled static runtime metadata */
  MessageArena _source_location_arena{message_block_capacity};

  /** _reader_pos starts again from 0 when the storage is replaced */
  size_t _popped_events_before_reset{0};
};

} // namespace detail

QUILL_END_NAMESPACE
