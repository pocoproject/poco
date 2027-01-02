/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/UserClockSource.h" // IWYU pragma: export
#include "quill/core/Attributes.h"
#include "quill/core/BoundedSPSCQueue.h"
#include "quill/core/ChronoTimeUtils.h"
#include "quill/core/ClockSource.h"
#include "quill/core/Codec.h"
#include "quill/core/Common.h"
#include "quill/core/FrontendOptions.h" // IWYU pragma: export
#include "quill/core/InlinedVector.h"
#include "quill/core/LogLevel.h" // IWYU pragma: export
#include "quill/core/LoggerBase.h"
#include "quill/core/MacroMetadata.h"           // IWYU pragma: export
#include "quill/core/Metric.h"                  // IWYU pragma: export
#include "quill/core/PatternFormatterOptions.h" // IWYU pragma: export
#include "quill/core/QuillError.h"              // IWYU pragma: export
#include "quill/core/Rdtsc.h"
#include "quill/core/ThreadContextManager.h"
#include "quill/core/ThreadPrimitives.h"
#include "quill/core/UnboundedSPSCQueue.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <initializer_list>
  #include <memory>
  #include <string>
  #include <string_view>
  #include <type_traits>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

#if defined(_WIN32) && defined(_MSC_VER)
  // silence msvc warning C4702: unreachable code
  #pragma warning(push)
  #pragma warning(disable : 4702)
#endif

/** Forward Declarations **/
QUILL_BEGIN_EXPORT

class Sink;

QUILL_END_EXPORT

namespace detail
{
class LoggerManager;

class BackendWorker;

// A retry can reuse the size calculated before a reservation miss. Its metadata is
// present only for a literal call through the macro-free API.
struct RetryWrite
{
  size_t total_size;
  StaticRuntimeMetadata const* metadata;
};

/**
 * A class rather than an alias of a constexpr function call: a specialisation is instantiated once
 * per argument type, while the call is evaluated again at each use of the alias
 */
template <typename Arg>
struct log_statement_arg
{
private:
  using arg_t = remove_cvref_t<Arg>;

  // The Microsoft x64 ABI passes 16-byte aggregates indirectly, so copying them into a
  // temporary before a call costs more than forwarding the existing reference.
  // System V x64 and AArch64 can pass two-word aggregates in registers.
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
  static constexpr size_t max_by_value_size = sizeof(uintptr_t);
#else
  static constexpr size_t max_by_value_size = sizeof(uintptr_t) * 2u;
#endif

  // The forwarded argument must also construct the parameter. A trivial copy constructor
  // can coexist with a deleted move constructor, which a temporary would select.
  // Arrays are passed by reference. One of unknown bound, such as char[], has no size.
  static constexpr bool by_value = std::is_trivially_copyable_v<arg_t> &&
    std::is_trivially_copy_constructible_v<arg_t> &&
    std::is_trivially_constructible_v<arg_t, Arg&&> && !std::is_array_v<arg_t> &&
    (sizeof(std::conditional_t<std::is_array_v<arg_t>, char, arg_t>) <= max_by_value_size);

public:
  using type = std::conditional_t<by_value, arg_t, Arg&&>;

  // Compute the policy once per argument type. A mixed pack can share its writer if
  // all codecs are built in, no array needs inline stores and a string is passed indirectly.
  static constexpr bool can_share = builtin_codec_v<arg_t> && !std::is_array_v<arg_t>;
  static constexpr bool indirect_string = !by_value && !may_use_size_cache_v<arg_t>;

  // A two-word string view can spill to the stack when a mixed call runs out of registers.
  // Only pass numbers by value on the hot path.
  using hot_type = std::conditional_t<std::is_arithmetic_v<arg_t> || std::is_enum_v<arg_t>, type, Arg&&>;
};

/**
 * @param max_size the largest value of size_t
 * @param queue_header_size the size of the header that precedes every record in the queue
 * @return the most bytes of a binary record. Its length is encoded in 32 bits, and the space
 * that is reserved for it in the queue, with the header and the length before the bytes, has to
 * be a size that size_t can hold: on a 32-bit platform it would wrap around otherwise
 */
QUILL_NODISCARD constexpr uint64_t max_binary_record_size(uint64_t max_size, uint64_t queue_header_size) noexcept
{
  uint64_t const max_encoded_length = UINT32_MAX - 1u;
  uint64_t const max_reservable = max_size - queue_header_size - sizeof(uint32_t);
  return (max_reservable < max_encoded_length) ? max_reservable : max_encoded_length;
}

/** Writes the size - 1 bytes of `str`, which may be nullptr, and a null character */
QUILL_ATTRIBUTE_HOT inline void encode_c_string(std::byte*& buffer, char const* str, uint32_t size) noexcept
{
  if (QUILL_LIKELY(str != nullptr))
  {
    std::memcpy(buffer, str, size - 1u);
  }

  buffer[size - 1u] = std::byte{'\0'};
  buffer += size;
}

/**
 * Writes the fields of `metadata` at their offsets. A copy of the whole struct can take a vector
 * register, and its size and padding depend on the ABI, e.g. it is 20 bytes on 32-bit x86
 */
QUILL_ATTRIBUTE_HOT inline void encode_static_runtime_metadata(std::byte*& buffer,
                                                               detail::StaticRuntimeMetadata const& metadata) noexcept
{
  std::memcpy(buffer + offsetof(detail::StaticRuntimeMetadata, fmt), &metadata.fmt, sizeof(metadata.fmt));
  std::memcpy(buffer + offsetof(detail::StaticRuntimeMetadata, file), &metadata.file,
              sizeof(metadata.file));
  std::memcpy(buffer + offsetof(detail::StaticRuntimeMetadata, function), &metadata.function,
              sizeof(metadata.function));
#if defined(_MSC_VER) && !defined(__clang__)
  // MSVC writes the two 32-bit fields of a call site's FormatString with two 4-byte stores. One
  // 8-byte load of both cannot be forwarded from them and waits until both reach the cache, so
  // they are copied one at a time. GCC and clang write both with one store
  constexpr size_t fields_offset = offsetof(detail::StaticRuntimeMetadata, fields);
  std::memcpy(buffer + fields_offset + offsetof(detail::StaticRuntimeMetadata::PackedFields, source),
              &metadata.fields.source, sizeof(metadata.fields.source));
  std::memcpy(buffer + fields_offset + offsetof(detail::StaticRuntimeMetadata::PackedFields, format),
              &metadata.fields.format, sizeof(metadata.fields.format));
#else
  std::memcpy(buffer + offsetof(detail::StaticRuntimeMetadata, fields), &metadata.fields,
              sizeof(metadata.fields));
#endif
  buffer += sizeof(detail::StaticRuntimeMetadata);
}

/**
 * Writes the metadata of a MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy record as the
 * backend decodes it with Codec: the format string with its null character, the file and the
 * function pointers, the tags with their null character, the line and the log level
 * @param fmt_size the length of `fmt` plus one, as is tags_size of `tags`
 */
QUILL_ATTRIBUTE_HOT inline void encode_hybrid_copy_metadata(std::byte*& buffer, char const* fmt, uint32_t fmt_size,
                                                            char const* file, char const* function,
                                                            char const* tags, uint32_t tags_size,
                                                            uint32_t line, LogLevel log_level) noexcept
{
  encode_c_string(buffer, fmt, fmt_size);

  void const* const file_ptr = file;
  void const* const function_ptr = function;
  std::memcpy(buffer, &file_ptr, sizeof(file_ptr));
  buffer += sizeof(file_ptr);
  std::memcpy(buffer, &function_ptr, sizeof(function_ptr));
  buffer += sizeof(function_ptr);

  encode_c_string(buffer, tags, tags_size);

  std::memcpy(buffer, &line, sizeof(line));
  buffer += sizeof(line);
  std::memcpy(buffer, &log_level, sizeof(log_level));
  buffer += sizeof(log_level);
}
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * @brief Thread safe logger.
 *
 * Logger must be obtained from Frontend, e.g. with create_or_get_logger(), therefore, constructors
 * are private
 */
template <typename TFrontendOptions>
class LoggerImpl : public detail::LoggerBase
{
public:
  using frontend_options_t = TFrontendOptions;

  static_assert(std::is_base_of_v<FrontendOptions, frontend_options_t>,
                "Custom frontend options must derive from quill::FrontendOptions");

  /**
   * @private The level check of the log macros. Without FrontendOptions::check_runtime_log_level
   * it is always true, except for LogLevel::Backtrace.
   */
  template <LogLevel log_statement_level>
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool is_statement_enabled() const noexcept
  {
    if constexpr (frontend_options_t::check_runtime_log_level || (log_statement_level == LogLevel::Backtrace))
    {
      return this->template should_log_statement<log_statement_level>();
    }
    else
    {
      return true;
    }
  }

  /** @private The check of LOG_BINARY: LogLevel::None mutes the logger, if it checks its level */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool is_binary_enabled() const noexcept
  {
    return !frontend_options_t::check_runtime_log_level || (get_log_level() != LogLevel::None);
  }

  using clock_type = typename frontend_options_t::clock_type;

  static constexpr bool using_runtime_clock = std::is_same_v<clock_type, ClockSource>;
  using clock_object_t = std::conditional_t<using_runtime_clock, UserClockSource, clock_type>;
  using clock_source_t = std::conditional_t<using_runtime_clock, ClockSource, UserClockRef<clock_type>>;

  static_assert(std::is_base_of_v<UserClockSource, clock_object_t>,
                "FrontendOptions::clock_type must be ClockSource or derive from UserClockSource");

  static constexpr bool using_unbounded_queue =
    (frontend_options_t::queue_type == QueueType::UnboundedBlocking) ||
    (frontend_options_t::queue_type == QueueType::UnboundedDropping);

  using queue_t =
    std::conditional_t<using_unbounded_queue, detail::UnboundedSPSCQueue, detail::BoundedSPSCQueue>;

  /** The most bytes of a binary record, see log_binary() and detail::max_binary_record_size() */
  static constexpr size_t max_binary_record_size{
    static_cast<size_t>(detail::max_binary_record_size(SIZE_MAX, 4u * sizeof(uint64_t)))};

  /***/
  LoggerImpl(LoggerImpl const&) = delete;

  LoggerImpl& operator=(LoggerImpl const&) = delete;

  ~LoggerImpl() override = default;

  /**
   * Push a log message to the spsc queue to be logged by the backend thread.
   * One spsc queue per caller thread.
   * This is the fastest way possible to log
   * @note This function is thread-safe.
   * @tparam NumFields the least number of arguments that the format string needs. The logging
   * macros pass MacroMetadata::num_fields()
   * @param macro_metadata metadata of the log message
   * @param fmt_args arguments
   *
   * @return true if the message is written to the queue, false if it is dropped
   */
  template <size_t NumFields = 0, typename... Args>
  QUILL_ATTRIBUTE_HOT bool log_statement(MacroMetadata const* macro_metadata, Args&&... fmt_args)
  {
    static_assert(
      NumFields <= sizeof...(Args),
      "\n\n"
      "The format string of a log statement has more {} fields than the statement has arguments.\n"
      "Add the missing arguments, or write {{ and }} for braces that are part of the text.\n");

    // MSVC inlines small records only when the writer is in this function
#if !defined(_MSC_VER) || defined(__clang__)
    if constexpr (!detail::framed_record_v<Args...>)
    {
      return _log_statement<typename detail::log_statement_arg<Args>::hot_type...>(
        macro_metadata, static_cast<Args&&>(fmt_args)...);
    }
    else
    {
      // A custom codec can depend on the original value category even for an enum.
      return _log_statement<Args&&...>(macro_metadata, static_cast<Args&&>(fmt_args)...);
    }
  }

private:
  template <typename... Args>
  QUILL_ATTRIBUTE_HOT bool _log_statement(MacroMetadata const* macro_metadata, Args... fmt_args)
  {
#endif

    QUILL_ASSERT(
      macro_metadata->event() != MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy &&
        macro_metadata->event() != MacroMetadata::Event::LogWithRuntimeMetadataShallowCopy &&
        macro_metadata->event() != MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy &&
        macro_metadata->event() != MacroMetadata::Event::LogWithStaticRuntimeMetadata,
      "log_statement() should not be called with MacroMetadata::Event::LogWithRuntimeMetadata");

    QUILL_ASSERT(_valid.load(std::memory_order_acquire),
                 "Attempting to log with an invalidated logger");

    // MSVC duplicates large string writers at every site. Avoid instantiating this fold
    // on other compilers, where the normal inlining decisions work better.
#if defined(_MSC_VER) && !defined(__clang__)
    constexpr bool share = using_runtime_clock && (detail::log_statement_arg<Args>::can_share && ...) &&
      (detail::log_statement_arg<Args>::indirect_string || ...);
#else
    QUILL_MAYBE_UNUSED constexpr bool share = false;
#endif
    if constexpr (share)
    {
      return _write_record<Args...>(macro_metadata, _thread_context, static_cast<Args&&>(fmt_args)...);
    }
    else
    {
      // For runtime clock selection, keep non-TSC reads in the noinline helper. A shared writer
      // plus non-TSC wrapper added extra Args... instantiations per signature; joining runtime
      // clock calls into this body instead introduced TSC register saves in our assembly probes.
      if constexpr (using_runtime_clock)
      {
        if (_clock_source != ClockSourceType::Tsc)
        {
          return _log_statement_noinline<Args...>(macro_metadata, 0, nullptr, static_cast<Args&&>(fmt_args)...);
        }
      }

      detail::ThreadContext* const thread_context = _thread_context;

      if (QUILL_UNLIKELY(thread_context == nullptr))
      {
        if constexpr (!use_cold_retry)
        {
          return _log_statement_noinline<Args...>(macro_metadata, 0, nullptr, static_cast<Args&&>(fmt_args)...);
        }
        else
        {
          return _write_record<Args...>(macro_metadata, detail::RetryWrite{0, nullptr},
                                        static_cast<Args&&>(fmt_args)...);
        }
      }

      queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

      size_t const total_size = s_header_size + detail::args_size_prefix_v<Args...> +
        detail::compute_encoded_size_and_cache_string_lengths(
                                  thread_context->get_conditional_arg_size_cache(), fmt_args...);

      auto const reservation = queue.prepare_write_reserve_cached(total_size);

      if (QUILL_UNLIKELY(reservation.write_buffer == nullptr))
      {
        // Pass the computed size: the size cache already holds this call's encoded arguments
        if constexpr (!use_cold_retry)
        {
          return _log_statement_noinline<Args...>(macro_metadata, total_size, nullptr,
                                                  static_cast<Args&&>(fmt_args)...);
        }
        else
        {
          return _write_record<Args...>(macro_metadata, detail::RetryWrite{total_size, nullptr},
                                        static_cast<Args&&>(fmt_args)...);
        }
      }

      if (total_size > detail::prefetched_record_min_size)
      {
        // For a fixed-size signature the comparison is constant, so a small record compiles it out
        detail::prefetch_record_for_write(reservation.write_buffer, total_size);
      }

      std::byte* write_buffer = reservation.write_buffer + s_header_size;

      detail::encode_args_size<detail::framed_record_v<Args...>>(
        write_buffer, reservation.write_buffer + total_size);
      detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(),
                     static_cast<decltype(fmt_args)&&>(fmt_args)...);

      QUILL_ASSERT_WITH_FMT(
        total_size == static_cast<size_t>(write_buffer - reservation.write_buffer),
        "Encoded bytes mismatch in log_statement(): total_size=%zu, actual_encoded=%zu, msg=\"%s\"", total_size,
        static_cast<size_t>(write_buffer - reservation.write_buffer), macro_metadata->message_format());

      _encode_header<true>(reservation.write_buffer, macro_metadata,
                           reinterpret_cast<uintptr_t>(detail::decoder_ptr<Args...>));

      queue.finish_and_commit_write(total_size);

      _flush_after_log_statement_if_needed(macro_metadata);
      return true;
    }
  }

public:
  /**
   * Push a binary record to the spsc queue to be written by the backend thread.
   *
   * The backend passes the bytes as they are to Sink::write_binary() of each sink of this logger.
   * With FrontendOptions::check_runtime_log_level enabled, LogLevel::None suppresses binary writes.
   * Other levels admit them. Binary records bypass formatting, sink filters and immediate flushing,
   * and are ordered by timestamp with the other events.
   *
   * @note This function is thread-safe. The bytes are copied, so `data` may be changed or
   * destroyed after it returns.
   * @param macro_metadata metadata of the call, e.g. its source location, that the sinks get with
   * the bytes. Its event is MacroMetadata::Event::Binary. The queue keeps this pointer, so the
   * metadata and the strings it refers to have to stay valid until the backend has written the
   * record: define it `static constexpr` with string literals, as LOG_BINARY does for its call site
   * @param data the bytes to write
   * @param size the number of bytes, at most max_binary_record_size
   *
   * @throws QuillError if an enabled record is larger than max_binary_record_size
   * @return true if the record is written to the queue, false if it is disabled or dropped
   */
  QUILL_ATTRIBUTE_HOT bool log_binary(MacroMetadata const* macro_metadata, void const* data, size_t size)
  {
    if constexpr (frontend_options_t::check_runtime_log_level)
    {
      if (get_log_level() == LogLevel::None)
      {
        return false;
      }
    }

    return enqueue_binary(macro_metadata, data, size);
  }

  /** @private Shared by LOG_BINARY and log_binary() after level filtering. */
  QUILL_ATTRIBUTE_HOT bool enqueue_binary(MacroMetadata const* macro_metadata, void const* data, size_t size)
  {
    QUILL_ASSERT(macro_metadata->event() == MacroMetadata::Event::Binary,
                 "log_binary() should only be called with MacroMetadata::Event::Binary");

    QUILL_ASSERT((data != nullptr) || (size == 0),
                 "log_binary() requires data when size is not zero");

    if (QUILL_UNLIKELY(size > max_binary_record_size))
    {
      _throw_binary_record_too_large();
    }

    // A string view is encoded as its length followed by its bytes
    return this->log_statement(macro_metadata, std::string_view{static_cast<char const*>(data), size});
  }

  /**
   * Push a binary record that is given in two parts, e.g. a header that the caller builds for
   * data it has received. The sinks get one record, the bytes of the header followed by the data,
   * so nothing can come between the two in the output and the data is copied once.
   *
   * See log_binary(MacroMetadata const*, void const*, size_t)
   *
   * @param macro_metadata metadata of the call
   * @param header the bytes that the record starts with
   * @param header_size the number of bytes of the header
   * @param data the bytes that follow the header
   * @param size the number of bytes of the data. The two sizes add up to at most
   * max_binary_record_size
   *
   * @throws QuillError if an enabled record is larger than max_binary_record_size
   * @return true if the record is written to the queue, false if it is disabled or dropped
   */
  QUILL_ATTRIBUTE_HOT bool log_binary(MacroMetadata const* macro_metadata, void const* header,
                                      size_t header_size, void const* data, size_t size)
  {
    if constexpr (frontend_options_t::check_runtime_log_level)
    {
      if (get_log_level() == LogLevel::None)
      {
        return false;
      }
    }

    QUILL_ASSERT(macro_metadata->event() == MacroMetadata::Event::Binary,
                 "log_binary() should only be called with MacroMetadata::Event::Binary");

    QUILL_ASSERT(((header != nullptr) || (header_size == 0)) && ((data != nullptr) || (size == 0)),
                 "log_binary() requires a header and data when their sizes are not zero");

    if (QUILL_UNLIKELY((header_size > max_binary_record_size) || (size > (max_binary_record_size - header_size))))
    {
      _throw_binary_record_too_large();
    }

    return this->log_statement(macro_metadata,
                               detail::BinaryBuffers{header, data, static_cast<uint32_t>(header_size),
                                                     static_cast<uint32_t>(size)});
  }

  /**
   * Push a compact metric sample to the spsc queue to be processed by the backend thread.
   * The queue stores only the value. Static metric identity and labels are carried by
   * MetricMetadata via the existing MacroMetadata pointer in the event header.
   *
   * Metrics never participate in logger immediate-flush behavior; sinks decide their own flush
   * or batching strategy on the backend thread.
   *
   * @note This function is thread-safe.
   * @param metric_metadata metadata of the metric event
   * @param value metric value
   *
   * @return true if the metric sample is written to the queue, false if it is dropped
   */
  QUILL_ATTRIBUTE_HOT bool publish_metric(MetricMetadata const* metric_metadata, double value)
  {
    QUILL_ASSERT(metric_metadata != nullptr,
                 "publish_metric() requires a valid MetricMetadata pointer");

    QUILL_ASSERT(metric_metadata->event() == MacroMetadata::Event::Metric,
                 "publish_metric() should only be called with MacroMetadata::Event::Metric");

    QUILL_ASSERT(_valid.load(std::memory_order_acquire),
                 "Attempting to log with an invalidated logger");

    if constexpr (using_runtime_clock)
    {
      if (_clock_source != ClockSourceType::Tsc)
      {
        return _publish_metric_noinline(metric_metadata, value);
      }
    }

    detail::ThreadContext* const thread_context = _thread_context;

    if (QUILL_UNLIKELY(thread_context == nullptr))
    {
      if constexpr (using_runtime_clock)
      {
        return _publish_metric_noinline(metric_metadata, value);
      }
      else
      {
        return _publish_metric_noinline_cold(metric_metadata, value);
      }
    }

    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    constexpr size_t total_size = s_header_size;

    auto const reservation = queue.prepare_write_reserve_cached(total_size);

    if (QUILL_UNLIKELY(reservation.write_buffer == nullptr))
    {
      if constexpr (using_runtime_clock)
      {
        return _publish_metric_noinline(metric_metadata, value);
      }
      else
      {
        return _publish_metric_noinline_cold(metric_metadata, value);
      }
    }

    // Since the decoder ptr is unused in the header we can use it to store the value
    uint64_t value_bits;
    std::memcpy(&value_bits, &value, sizeof(value_bits));

    _encode_header<true>(reservation.write_buffer, metric_metadata, value_bits);

    // Commit from the reserved position, so that the write position is not loaded again
    queue.finish_and_commit_write_reservation(reservation.writer_pos + total_size);
    _flush_after_log_statement_if_needed(metric_metadata);

    return true;
  }

  /**
   * Publishes a sample with runtime labels, copying the name and labels into the queue.
   * The backend resolves a stable MetricMetadata for each distinct name/label combination.
   * Unlike publish_metric(), this copies strings on every call. Metadata is retained for the
   * program's lifetime. Metrics do not trigger immediate flushing.
   *
   * @note This function is thread-safe. Input strings may be changed or destroyed after it returns.
   * @return true if queued, false if dropped by the configured queue policy
   */
  bool publish_dynamic_metric(std::string_view metric_name, std::vector<MetricLabel> const& labels, double value)
  {
    return _publish_dynamic_metric(metric_name, labels, value);
  }

  /**
   * Publishes a sample with runtime labels given inline, e.g.
   * `publish_dynamic_metric("requests_total", {{"method", method}, {"status", "200"}}, 1.0)`.
   * Unlike the std::vector<MetricLabel> overload, this does not allocate on the calling thread.
   *
   * @note This function is thread-safe. Input strings may be changed or destroyed after it returns.
   * @return true if queued, false if dropped by the configured queue policy
   */
  bool publish_dynamic_metric(std::string_view metric_name,
                              std::initializer_list<MetricLabelView> labels, double value)
  {
    return _publish_dynamic_metric(metric_name, labels, value);
  }

  /**
   * Sets or replaces one or more MDC fields for the calling thread.
   *
   * The supplied fields are propagated asynchronously to the backend thread and then appended to
   * subsequent log messages from the same frontend thread until erased or cleared.
   *
   * This operation is not on the hot path. On frontend threads, if a dropping queue is configured
   * and is temporarily full, this function retries until the control event is queued. While no
   * backend runs, a full dropping queue drops the event instead.
   * An event larger than a bounded queue's capacity is rejected with QuillError.
   */
  template <typename... Args>
  void set_mdc(Args&&... args)
  {
    static_assert(sizeof...(Args) > 0, "logger->set_mdc(...) expects key, value pairs");
    static_assert(
      (sizeof...(Args) % 2u) == 0u,
      "logger->set_mdc(...) expects an even number of arguments: key, value, key, value...");

    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::MdcSet};

    _enqueue_control_event(&macro_metadata, static_cast<Args&&>(args)...);
  }

  /** Restores the calling thread's previous MDC at the end of the scope. */
  class ScopedMdc
  {
  public:
    ScopedMdc(ScopedMdc const&) = delete;
    ScopedMdc& operator=(ScopedMdc const&) = delete;

    ~ScopedMdc() noexcept
    {
      if (_logger)
      {
        static constexpr MacroMetadata pop{
          "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::MdcPop};
        _logger->_enqueue_control_event(&pop);
      }
    }

  private:
    friend class LoggerImpl;
    explicit ScopedMdc(LoggerImpl* owner) noexcept : _logger(owner) {}
    LoggerImpl* _logger;
  };

  /**
   * Sets key/value pairs as in set_mdc(). Keep the guard on this thread and destroy it
   * before removing the logger. Nested scopes restore the entire previous context.
   * @note Not for sinks and other backend callbacks, where a full bounded queue loses the event
   * that restores the context. Add the values to the message there.
   */
  template <typename... Args>
  QUILL_NODISCARD ScopedMdc scoped_mdc(Args&&... args)
  {
    static_assert(sizeof...(Args) > 0 && sizeof...(Args) % 2 == 0,
                  "logger->scoped_mdc(...) expects key, value pairs");
    static constexpr MacroMetadata push{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::MdcPush};
    bool const queued = _enqueue_control_event(&push, static_cast<Args&&>(args)...);
    return ScopedMdc{queued ? this : nullptr};
  }

  /**
   * Erases one or more MDC fields for the calling thread.
   *
   * Missing keys are ignored. On frontend threads, the operation retries until queued when a
   * dropping queue is temporarily full. While no backend runs, a full dropping queue drops it.
   */
  template <typename... Keys>
  void erase_mdc(Keys&&... keys)
  {
    static_assert(sizeof...(Keys) > 0, "logger->erase_mdc(...) expects one or more keys");

    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::MdcErase};

    _enqueue_control_event(&macro_metadata, static_cast<Keys&&>(keys)...);
  }

  /**
   * Clears all MDC fields for the calling thread.
   *
   * On frontend threads, the operation retries until queued when a dropping queue is temporarily
   * full. While no backend runs, a full dropping queue drops it.
   */
  void clear_mdc()
  {
    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::MdcClear};

    _enqueue_control_event(&macro_metadata);
  }

  /**
   * Push a log message of the macro-free functions, see LogFunctions.h, to the spsc queue to be
   * logged by the backend thread.
   *
   * @note This function is thread-safe.
   * @param log_level Severity level of the log message
   * @param format The format string, source location and line of the call. When its
   * `metadata.has_literal_metadata()` is true the strings are literals that the record refers to, as the record of
   * a macro refers to its metadata. Otherwise the format string is copied with the tags, as by
   * log_statement_runtime_metadata() with MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy
   * @param tags Tags of the call, or nullptr. A call with tags copies its format string
   * @param fmt_args Format arguments for the log message
   *
   * @return true if the message is written to the queue, false if it is dropped
   */
  template <typename Format, typename... Args>
  QUILL_ATTRIBUTE_HOT bool log_statement_macro_free(LogLevel log_level, Format const& format,
                                                    char const* tags, Args&&... fmt_args)
  {
    auto const& metadata = format.metadata;
    QUILL_ASSERT(!metadata.has_literal_metadata() || (tags == nullptr),
                 "log_statement_macro_free() copies the format string of a call with tags");

    QUILL_ASSERT(_valid.load(std::memory_order_acquire),
                 "Attempting to log with an invalidated logger");

    if constexpr (Format::supports_literal_records)
    {
      if (metadata.has_literal_metadata())
      {
        // Literal records carry the source location and format after the header.
        size_t const level_index = static_cast<size_t>(log_level);
        MacroMetadata const* const macro_metadata =
          &s_static_runtime_metadata[(level_index < LogLevelCount) ? level_index : static_cast<size_t>(LogLevel::None)];

#if defined(_MSC_VER) && !defined(__clang__)
        // MSVC keeps this function out of line. Handle queue misses and other clocks here, so
        // that calls through both APIs do not instantiate two writers per signature.
        constexpr bool reserve_locally = using_runtime_clock;
#else
        constexpr bool reserve_locally = false;
#endif

        // The slow path takes a copy of the metadata, which lets the caller keep it in registers when
        // it is a constant: the address of `metadata` itself would have to be taken on the fast path
        if constexpr (using_runtime_clock && !reserve_locally)
        {
          if (QUILL_UNLIKELY(_clock_source != ClockSourceType::Tsc))
          {
            detail::StaticRuntimeMetadata const metadata_copy{metadata};
            return _log_statement_noinline<Args...>(macro_metadata, 0, &metadata_copy,
                                                    static_cast<Args&&>(fmt_args)...);
          }
        }

        detail::ThreadContext* thread_context = _thread_context;

        if (QUILL_UNLIKELY(thread_context == nullptr))
        {
          if constexpr (reserve_locally)
          {
            thread_context = detail::get_local_thread_context<frontend_options_t>();
            _thread_context = thread_context;
          }
          else
          {
            detail::StaticRuntimeMetadata const metadata_copy{metadata};
            if constexpr (!use_cold_retry)
            {
              return _log_statement_noinline<Args...>(macro_metadata, 0, &metadata_copy,
                                                      static_cast<Args&&>(fmt_args)...);
            }
            else
            {
              return _write_record<Args...>(macro_metadata, detail::RetryWrite{0, &metadata_copy},
                                            static_cast<Args&&>(fmt_args)...);
            }
          }
        }

        queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

        size_t const total_size = s_header_size + sizeof(detail::StaticRuntimeMetadata) +
          detail::args_size_prefix_v<Args...> +
          detail::compute_encoded_size_and_cache_string_lengths(
                                    thread_context->get_conditional_arg_size_cache(), fmt_args...);

        auto reservation = queue.prepare_write_reserve_cached(total_size);

        if (QUILL_UNLIKELY(reservation.write_buffer == nullptr))
        {
          if constexpr (reserve_locally)
          {
            reservation.write_buffer = _reserve_queue_space(queue, total_size, macro_metadata, thread_context);
            if (QUILL_UNLIKELY(reservation.write_buffer == nullptr))
            {
              return false;
            }
          }
          else
          {
            detail::StaticRuntimeMetadata const metadata_copy{metadata};
            if constexpr (!use_cold_retry)
            {
              return _log_statement_noinline<Args...>(macro_metadata, total_size, &metadata_copy,
                                                      static_cast<Args&&>(fmt_args)...);
            }
            else
            {
              return _write_record<Args...>(macro_metadata, detail::RetryWrite{total_size, &metadata_copy},
                                            static_cast<Args&&>(fmt_args)...);
            }
          }
        }

        if (total_size > detail::prefetched_record_min_size)
        {
          detail::prefetch_record_for_write(reservation.write_buffer, total_size);
        }

        std::byte* write_buffer = reservation.write_buffer + s_header_size;

        detail::encode_static_runtime_metadata(write_buffer, metadata);

        detail::encode_args_size<detail::framed_record_v<Args...>>(
          write_buffer, reservation.write_buffer + total_size);
        detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(),
                       static_cast<decltype(fmt_args)&&>(fmt_args)...);

        QUILL_ASSERT_WITH_FMT(
          total_size == static_cast<size_t>(write_buffer - reservation.write_buffer),
          "Encoded bytes mismatch in log_statement_macro_free(): total_size=%zu, "
          "actual_encoded=%zu, fmt=\"%s\"",
          total_size, static_cast<size_t>(write_buffer - reservation.write_buffer), metadata.fmt);

        _encode_header<!reserve_locally>(reservation.write_buffer, macro_metadata,
                                         reinterpret_cast<uintptr_t>(detail::decoder_ptr<Args...>));

        // Also rounds the record up to its alignment
        queue.finish_and_commit_write(total_size);

        _flush_after_log_statement_if_needed();
        return true;
      }
    }

    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    uint32_t const line = metadata.copied_line();
    uint32_t const fmt_size = detail::clamp_encoded_string_length(detail::safe_strnlen(metadata.fmt) + 1u);
    uint32_t const tags_size = detail::clamp_encoded_string_length(detail::safe_strnlen(tags) + 1u);

    size_t const total_size = s_header_size + fmt_size + (sizeof(void const*) * 2u) + tags_size +
      sizeof(line) + sizeof(log_level) + detail::args_size_prefix_v<Args...> +
      detail::compute_encoded_size_and_cache_string_lengths(
                                thread_context->get_conditional_arg_size_cache(), fmt_args...);

    std::byte* const write_begin =
      _reserve_queue_space(queue, total_size, &s_hybrid_copy_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    if (total_size > detail::prefetched_record_min_size)
    {
      detail::prefetch_record_for_write(write_begin, total_size);
    }

    std::byte* write_buffer = write_begin + s_header_size;

    detail::encode_hybrid_copy_metadata(write_buffer, metadata.fmt, fmt_size, metadata.file,
                                        metadata.function, tags, tags_size, line, log_level);

    detail::encode_args_size<detail::framed_record_v<Args...>>(write_buffer, write_begin + total_size);
    detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(),
                   static_cast<decltype(fmt_args)&&>(fmt_args)...);

    QUILL_ASSERT_WITH_FMT(total_size == static_cast<size_t>(write_buffer - write_begin),
                          "Encoded bytes mismatch in log_statement_macro_free(): total_size=%zu, "
                          "actual_encoded=%zu, fmt=\"%s\"",
                          total_size, static_cast<size_t>(write_buffer - write_begin), metadata.fmt);

    _encode_header(write_begin, &s_hybrid_copy_metadata,
                   reinterpret_cast<uintptr_t>(detail::decoder_ptr<Args...>));

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed();

    return true;
  }

  /**
   * @brief Push a log message with runtime metadata to the spsc queue to be logged by the backend thread.
   *
   * Similar to log_statement but allows passing metadata that is only available at runtime.
   *
   * @note This function is thread-safe.
   * @param macro_metadata Metadata of the log message
   * @param fmt Format string for the log message
   * @param file_path Source file path where the log statement was called
   * @param function_name Function name where the log statement was called
   * @param tags Optional tags associated with the log message
   * @param line_number Line number in the source file
   * @param log_level Severity level of the log message
   * @param fmt_args Format arguments for the log message
   *
   * @return true if the message is written to the queue, false if it is dropped
   */
  template <typename... Args>
  QUILL_ATTRIBUTE_HOT bool log_statement_runtime_metadata(MacroMetadata const* macro_metadata,
                                                          char const* fmt, char const* file_path,
                                                          char const* function_name,
                                                          char const* tags, uint32_t line_number,
                                                          LogLevel log_level, Args&&... fmt_args)
  {
    QUILL_ASSERT(_valid.load(std::memory_order_acquire),
                 "Attempting to log with an invalidated logger");

    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    size_t total_size{s_header_size + detail::args_size_prefix_v<Args...>};
    uint32_t hybrid_fmt_len{0};
    uint32_t hybrid_tags_len{0};
    MacroMetadata::Event const event = macro_metadata->event();

    if (event == MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy)
    {
      // The hybrid path owns only fmt and tags. Cache their lengths in locals so the generic
      // argument-size cache is reserved for the format arguments and does not need four metadata
      // dispatches on every call.
      hybrid_fmt_len = detail::clamp_encoded_string_length(detail::safe_strnlen(fmt) + 1u);
      hybrid_tags_len = detail::clamp_encoded_string_length(detail::safe_strnlen(tags) + 1u);
      total_size += hybrid_fmt_len + (sizeof(void const*) * 2u) + hybrid_tags_len +
        sizeof(line_number) + sizeof(log_level);
      total_size += detail::compute_encoded_size_and_cache_string_lengths(
        thread_context->get_conditional_arg_size_cache(), fmt_args...);
    }
    else if (event == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy)
    {
      total_size += detail::compute_encoded_size_and_cache_string_lengths(
        thread_context->get_conditional_arg_size_cache(), fmt, file_path, function_name, tags,
        line_number, log_level, fmt_args...);
    }
    else if (event == MacroMetadata::Event::LogWithRuntimeMetadataShallowCopy)
    {
      total_size += detail::compute_encoded_size_and_cache_string_lengths(
        thread_context->get_conditional_arg_size_cache(), static_cast<void const*>(fmt),
        static_cast<void const*>(file_path), static_cast<void const*>(function_name),
        static_cast<void const*>(tags), line_number, log_level, fmt_args...);
    }
    else
    {
      QUILL_ASSERT(false,
                   "log_statement_runtime_metadata() should only be called with "
                   "MacroMetadata::Event::LogWithRuntimeMetadata");
      return false;
    }

    std::byte* const write_begin = _reserve_queue_space(queue, total_size, macro_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    if (total_size > detail::prefetched_record_min_size)
    {
      detail::prefetch_record_for_write(write_begin, total_size);
    }

    std::byte* write_buffer = write_begin + s_header_size;

    if (event == MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy)
    {
      detail::encode_hybrid_copy_metadata(write_buffer, fmt, hybrid_fmt_len, file_path, function_name,
                                          tags, hybrid_tags_len, line_number, log_level);
      detail::encode_args_size<detail::framed_record_v<Args...>>(write_buffer, write_begin + total_size);
      detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(),
                     static_cast<decltype(fmt_args)&&>(fmt_args)...);
    }
    else if constexpr (detail::framed_record_v<Args...>)
    {
      // The size of the arguments goes between the metadata and the arguments. Built-in arguments
      // are encoded with the metadata in one call, as splitting it makes compilers inline this
      // function into every call site. The two parts share the size cache, so continue its index.
      // A deep copy stores the strings in the queue, a shallow copy only their pointers
      uint32_t cache_index{0};

      if (event == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy)
      {
        detail::encode_from_cache_index(write_buffer, thread_context->get_conditional_arg_size_cache(), cache_index,
                                        fmt, file_path, function_name, tags, line_number, log_level);
      }
      else
      {
        detail::encode_from_cache_index(
          write_buffer, thread_context->get_conditional_arg_size_cache(), cache_index,
          static_cast<void const*>(fmt), static_cast<void const*>(file_path),
          static_cast<void const*>(function_name), static_cast<void const*>(tags), line_number, log_level);
      }

      detail::encode_args_size<true>(write_buffer, write_begin + total_size);
      detail::encode_from_cache_index(write_buffer, thread_context->get_conditional_arg_size_cache(),
                                      cache_index, static_cast<decltype(fmt_args)&&>(fmt_args)...);
    }
    else if (event == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy)
    {
      detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(), fmt, file_path, function_name,
                     tags, line_number, log_level, static_cast<decltype(fmt_args)&&>(fmt_args)...);
    }
    else
    {
      detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(),
                     static_cast<void const*>(fmt), static_cast<void const*>(file_path),
                     static_cast<void const*>(function_name), static_cast<void const*>(tags),
                     line_number, log_level, static_cast<decltype(fmt_args)&&>(fmt_args)...);
    }

    QUILL_ASSERT_WITH_FMT(total_size == static_cast<size_t>(write_buffer - write_begin),
                          "Encoded bytes mismatch in log_statement_runtime_metadata(): "
                          "total_size=%zu, actual_encoded=%zu, fmt=\"%s\"",
                          total_size, static_cast<size_t>(write_buffer - write_begin), fmt);

    _encode_header(write_begin, macro_metadata, reinterpret_cast<uintptr_t>(detail::decoder_ptr<Args...>));

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed();

    return true;
  }

  /**
   * Init a backtrace for this logger.
   * Stores messages logged with LOG_BACKTRACE in a ring buffer and displays them later on demand.
   * The backend applies both settings in queue order. Changing the capacity clears the ring.
   * @param max_capacity The max number of messages to store in the backtrace
   * @param flush_level If this logger logs any message higher or equal to this severity level, the backtrace will also get flushed.
   * Default level is None meaning the user has to call flush_backtrace explicitly
   */
  void init_backtrace(uint32_t max_capacity, LogLevel flush_level = LogLevel::None)
  {
    if (QUILL_UNLIKELY(max_capacity == 0))
    {
      QUILL_THROW(QuillError{"logger->init_backtrace(...) requires max_capacity > 0"});
    }

    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::InitBacktrace};

    // Apply both settings when the backend reaches this record.
    _enqueue_control_event(&macro_metadata, max_capacity, static_cast<uint8_t>(flush_level));
  }

  /**
   * Dump any stored backtrace messages
   */
  void flush_backtrace()
  {
    // we do not care about the other fields, except MacroMetadata::Event::FlushBacktrace
    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::FlushBacktrace};

    _enqueue_control_event(&macro_metadata);
  }

  /**
   * Blocks the calling thread until the backend has written the records that this thread logged
   * before the call and has flushed the sinks of all loggers.
   *
   * A record that another thread logged earlier can still be pending: to wait for it, call
   * flush_log() on that thread after the record.
   *
   * @param sleep_duration_ns The requested sleep in nanoseconds between retries when a dropping
   * queue is full and between checks for flush completion. Default is 100 nanoseconds.
   * The initial checks yield. On Windows a sleep is rounded up to whole milliseconds.
   * 0 always yields. A full blocking queue is retried as for a log record, every
   * FrontendOptions::blocking_queue_retry_interval_ns.
   *
   * @warning From the destructor of a static object, call this function only when the backend
   *          started before the object was constructed, and never in a Windows DLL.
   * @note Returns at once, without flushing, when no backend worker is running: before
   *       Backend::start(...), after Backend::stop(), or in a DLL or shared library with its own
   *       copy of Quill (see QUILL_DLL_EXPORT). Queued records stay queued until a backend runs. A
   *       call that has queued its request, or waits for space in a full blocking queue, when the
   *       backend stops keeps waiting for a backend, as a log call on that queue does.
   * @note This function will block the calling thread until the flush message is processed by the
   *       backend thread, with no timeout. An idle backend reads the message when its
   *       backend_options.sleep_duration ends: with a long sleep duration, e.g.
   *       std::chrono::minutes{1}, avoid calling this function or wake the backend with
   *       Backend::notify() from another thread.
   */
  // Not inlined: every log statement reaches this through the immediate-flush check, and inlining
  // the wait loops there costs each call site a stack frame and saved registers on its hot path.
  QUILL_NOINLINE void flush_log(uint32_t sleep_duration_ns = 100)
  {
    if (QUILL_UNLIKELY(detail::LoggerBase::is_current_thread_backend_thread()))
    {
      // flush_log() would wait on the backend worker to process the flush event,
      // but we are the backend worker — surface the misuse instead of self-deadlocking.
      QUILL_THROW(
        QuillError{"logger->flush_log() cannot be called from the backend worker thread"});
    }

    // The same check as log_statement()
    QUILL_ASSERT(_valid.load(std::memory_order_acquire),
                 "Attempting to log with an invalidated logger");

    if (QUILL_UNLIKELY(!detail::LoggerBase::is_backend_running()))
    {
      // No backend would process the request
      return;
    }

    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::Flush};

    std::atomic<bool> backend_thread_flushed{false};
    std::atomic<bool>* backend_thread_flushed_ptr = &backend_thread_flushed;

    // We do not want to drop the message if a dropping queue is used
    uint32_t attempt{0};
    while (!_enqueue_flush_event(&macro_metadata, reinterpret_cast<uintptr_t>(backend_thread_flushed_ptr)))
    {
      if constexpr (using_unbounded_queue)
      {
        if (_thread_context->last_event_larger_than_queue())
        {
          QUILL_THROW(QuillError{"Could not grow the queue to enqueue the flush request"});
        }
      }

      if (QUILL_UNLIKELY(!detail::LoggerBase::is_backend_running()))
      {
        // A full dropping queue that no backend would drain. A blocking queue waits for space
        // in _enqueue_flush_event() instead, as for any log record
        return;
      }

      detail::LoggerBase::wait_for_queue_space(attempt, sleep_duration_ns);
    }

    // The caller thread keeps checking the flag until the backend thread flushes. The queued
    // request holds the address of backend_thread_flushed, so this waits even if the backend stops
    // meanwhile: a backend started later processes the request.
    attempt = 0;
    while (!backend_thread_flushed.load())
    {
      detail::LoggerBase::wait_for_backend(attempt, sleep_duration_ns);
    }
  }

private:
  friend class detail::LoggerManager;
  friend class detail::BackendWorker;

  /**
   * Retry a full dropping queue while the backend can drain it. The backend thread cannot
   * wait for itself, and a record larger than a queue that failed to grow can never fit.
   */
  template <typename... Args>
  bool _enqueue_control_event(MacroMetadata const* macro_metadata, Args&&... args)
  {
    uint32_t attempt{0};
    while (!this->log_statement(macro_metadata, static_cast<Args&&>(args)...))
    {
      if (QUILL_UNLIKELY(detail::LoggerBase::is_current_thread_backend_thread()))
      {
        return false;
      }

      if (QUILL_UNLIKELY(_thread_context->last_event_larger_than_queue()))
      {
        return false;
      }

      if (QUILL_UNLIKELY(!detail::LoggerBase::is_backend_running()))
      {
        // A full dropping queue that no backend would drain
        return false;
      }

      // The backend can be slow to make room, e.g. while a sink waits for its file or console
      detail::LoggerBase::wait_for_queue_space(attempt, 100);
    }
    return true;
  }

  /**
   * Writes the record of flush_log(), the address of the flag that the backend sets. The backend
   * reads the address itself and calls no decoder, so this does not instantiate a
   * log_statement<uintptr_t> in every file that logs, where flush_log() is compiled
   */
  QUILL_NODISCARD bool _enqueue_flush_event(MacroMetadata const* macro_metadata, uintptr_t flush_flag)
  {
    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    constexpr size_t total_size = s_header_size + sizeof(flush_flag);

    std::byte* const write_begin = _reserve_queue_space(queue, total_size, macro_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    std::memcpy(write_begin + s_header_size, &flush_flag, sizeof(flush_flag));
    _encode_header(write_begin, macro_metadata, 0);

    queue.finish_and_commit_write(total_size);

    return true;
  }

  static_assert(sizeof(detail::FormatArgsDecoder) == sizeof(uintptr_t),
                "FormatArgsDecoder must fit in uintptr_t for header encoding");
  static_assert(sizeof(uintptr_t) <= sizeof(uint64_t),
                "Header encoding requires pointers to fit in 64 bits");
  static_assert(sizeof(double) == sizeof(uint64_t),
                "publish_metric stores a double in the uint64_t decoder slot of the header");

  static constexpr size_t s_header_size = 4 * sizeof(uint64_t);

  // A compile-time clock only needs the fallback on a miss. Keep it cold where the
  // compiler supports that hint. Otherwise use the normal size and metadata parameters.
  static constexpr bool use_cold_retry = !using_runtime_clock && QUILL_HAS_ATTRIBUTE(cold);

  /**
   * The metadata of the records of log_statement_macro_free() that refer to a literal format
   * string, by log level, which these records do not hold
   */
  static constexpr MacroMetadata s_static_runtime_metadata[LogLevelCount]{
    MacroMetadata{"", "", "", nullptr, LogLevel::TraceL3, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::TraceL2, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::TraceL1, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Debug, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Info, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Notice, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Warning, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Error, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Critical, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::Backtrace, MacroMetadata::Event::LogWithStaticRuntimeMetadata},
    MacroMetadata{"", "", "", nullptr, LogLevel::None, MacroMetadata::Event::LogWithStaticRuntimeMetadata}};

  /** The metadata of the records of log_statement_macro_free() that copy the format string */
  static constexpr MacroMetadata s_hybrid_copy_metadata{
    "", "", "", nullptr, LogLevel::None, MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy};

  static_assert(max_binary_record_size <= (SIZE_MAX - s_header_size - sizeof(uint32_t)),
                "The queue space of the largest binary record must not overflow size_t");

  /** Not inlined: it keeps the message of the error out of the callers of log_binary() */
  QUILL_NOINLINE QUILL_ATTRIBUTE_COLD static void _throw_binary_record_too_large()
  {
    QUILL_THROW(QuillError{"A binary record is larger than the maximum of " +
                           std::to_string(max_binary_record_size) + " bytes"});
  }

  /**
   * Asks a custom clock here, once, so that the backend never uses it: the application can destroy
   * the clock before the backend has written the last records
   */
  QUILL_NODISCARD static TimestampType _get_timestamp_type(ClockSourceType clock_source,
                                                           UserClockSource const* clock) noexcept
  {
    if (clock)
    {
      return clock->timestamp_type();
    }

    return (clock_source == ClockSourceType::Tsc) ? TimestampType::TscTicks : TimestampType::EpochNanoseconds;
  }

  /***/
  LoggerImpl(std::string logger_name, std::vector<std::shared_ptr<Sink>> sinks,
             PatternFormatterOptions pattern_formatter_options, ClockSourceType clock_source,
             clock_object_t* clock)
    : detail::LoggerBase(
        static_cast<std::string&&>(logger_name), static_cast<std::vector<std::shared_ptr<Sink>>&&>(sinks),
        static_cast<PatternFormatterOptions&&>(pattern_formatter_options),
        clock ? ClockSourceType::User : clock_source, clock, _get_timestamp_type(clock_source, clock))
  {
    if constexpr (!using_runtime_clock)
    {
      if (!clock)
      {
        QUILL_THROW(QuillError{"FrontendOptions::clock_type requires a clock object"});
      }
    }
  }

  /**
   * Reserves space for a metric when the fast path cannot commit it directly.
   * A runtime-selected system or user clock takes this path on every publish_metric() call.
   * Keep in sync with _publish_metric_noinline_cold() (duplicated instead of sharing an
   * always-inline helper to avoid extra template/optimizer overhead).
   */
  QUILL_NODISCARD QUILL_NOINLINE QUILL_NOCLONE bool _publish_metric_noinline(MetricMetadata const* metric_metadata,
                                                                             double value)
  {
    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    constexpr size_t total_size = s_header_size;

    std::byte* const write_begin = _reserve_queue_space(queue, total_size, metric_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    uint64_t value_bits;
    std::memcpy(&value_bits, &value, sizeof(value_bits));

    _encode_header(write_begin, metric_metadata, value_bits);

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed(metric_metadata);

    return true;
  }

  /**
   * With a compile-time clock, this writer runs only on thread-context initialization or when a
   * cached queue reservation misses. The backend may already have freed space.
   * Keep in sync with _publish_metric_noinline().
   */
  QUILL_NODISCARD QUILL_NOINLINE QUILL_NOCLONE QUILL_ATTRIBUTE_COLD bool _publish_metric_noinline_cold(
    MetricMetadata const* metric_metadata, double value)
  {
    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    constexpr size_t total_size = s_header_size;

    std::byte* const write_begin = _reserve_queue_space(queue, total_size, metric_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    uint64_t value_bits;
    std::memcpy(&value_bits, &value, sizeof(value_bits));

    _encode_header(write_begin, metric_metadata, value_bits);

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed(metric_metadata);

    return true;
  }

  /**
   * Shared writer for log_statement() and log_statement_macro_free(). Small, safely copyable
   * arguments are passed by value so the caller can keep them in registers. Other arguments
   * retain their original reference type.
   *
   * Handles calls that need a runtime clock read or a reservation retry outside the
   * inline writer. Keep the encoding in sync with _write_record(). Factoring these two
   * functions through a helper adds an instantiation per argument signature.
   * @param total_size the encoded size computed by the caller, or zero to compute it here.
   * Computing it twice would run a DirectFormatCodec formatter twice for one log call.
   * @param static_runtime_metadata the metadata that log_statement_macro_free() writes after the
   * header, nullptr for log_statement()
   */
  template <typename... OriginalArgs>
  QUILL_NODISCARD QUILL_NOINLINE QUILL_NOCLONE bool _log_statement_noinline(
    MacroMetadata const* macro_metadata, size_t total_size, detail::StaticRuntimeMetadata const* static_runtime_metadata,
    typename detail::log_statement_arg<OriginalArgs>::type... fmt_args)
  {
    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    if (total_size == 0)
    {
      size_t const metadata_size = static_runtime_metadata ? sizeof(detail::StaticRuntimeMetadata) : 0u;
      total_size = s_header_size + metadata_size + detail::args_size_prefix_v<OriginalArgs...> +
        detail::compute_encoded_size_and_cache_string_lengths(
                     thread_context->get_conditional_arg_size_cache(), fmt_args...);
    }

    std::byte* const write_begin = _reserve_queue_space(queue, total_size, macro_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    if (total_size > detail::prefetched_record_min_size)
    {
      // Loggers with a system or runtime user clock always take this path
      detail::prefetch_record_for_write(write_begin, total_size);
    }

    std::byte* write_buffer = write_begin + s_header_size;

    if (static_runtime_metadata != nullptr)
    {
      detail::encode_static_runtime_metadata(write_buffer, *static_runtime_metadata);
    }

    detail::encode_args_size<detail::framed_record_v<OriginalArgs...>>(write_buffer, write_begin + total_size);
    detail::encode(write_buffer, thread_context->get_conditional_arg_size_cache(),
                   static_cast<OriginalArgs&&>(fmt_args)...);

    QUILL_ASSERT_WITH_FMT(
      total_size == static_cast<size_t>(write_buffer - write_begin),
      "Encoded bytes mismatch in _log_statement_noinline(): total_size=%zu, "
      "actual_encoded=%zu, msg=\"%s\"",
      total_size, static_cast<size_t>(write_buffer - write_begin),
      static_runtime_metadata ? static_runtime_metadata->fmt : macro_metadata->message_format());

    _encode_header(write_begin, macro_metadata,
                   reinterpret_cast<uintptr_t>(detail::decoder_ptr<OriginalArgs...>));

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed(macro_metadata);

    return true;
  }

  /**
   * A shared string write receives the thread context from the caller. A retry with a
   * compile-time clock gets its size and any literal metadata instead. Only retries
   * use this function on compilers that place it in the cold section.
   */
  template <typename... OriginalArgs, typename State>
  QUILL_NODISCARD QUILL_NOINLINE QUILL_NOCLONE QUILL_ATTRIBUTE_COLD bool _write_record(
    MacroMetadata const* macro_metadata, State state,
    typename detail::log_statement_arg<OriginalArgs>::type... fmt_args)
  {
    // Runtime-clock calls here are always direct. All other callers supply RetryWrite.
    constexpr bool direct = using_runtime_clock;
    detail::ThreadContext* thread_context;
    size_t total_size = 0;
    detail::StaticRuntimeMetadata const* static_runtime_metadata = nullptr;
    if constexpr (direct)
    {
      thread_context = state;
    }
    else
    {
      thread_context = _thread_context;
      total_size = state.total_size;
      static_runtime_metadata = state.metadata;
    }

    if (QUILL_UNLIKELY(thread_context == nullptr))
    {
      thread_context = detail::get_local_thread_context<frontend_options_t>();
      _thread_context = thread_context;
    }

    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();
    auto& cache = thread_context->get_conditional_arg_size_cache();
    if constexpr (direct)
    {
      total_size = s_header_size + detail::compute_encoded_size_and_cache_string_lengths(cache, fmt_args...);
    }
    else if (total_size == 0)
    {
      size_t const metadata_size = static_runtime_metadata ? sizeof(detail::StaticRuntimeMetadata) : 0u;
      total_size = s_header_size + metadata_size + detail::args_size_prefix_v<OriginalArgs...> +
        detail::compute_encoded_size_and_cache_string_lengths(cache, fmt_args...);
    }

    std::byte* const cached = direct ? queue.prepare_write_reserve_cached(total_size).write_buffer : nullptr;
    std::byte* const write_begin =
      cached ? cached : _reserve_queue_space(queue, total_size, macro_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    if (total_size > detail::prefetched_record_min_size)
    {
      detail::prefetch_record_for_write(write_begin, total_size);
    }

    std::byte* write_buffer = write_begin + s_header_size;

    if constexpr (!direct)
    {
      if (static_runtime_metadata != nullptr)
      {
        detail::encode_static_runtime_metadata(write_buffer, *static_runtime_metadata);
      }
      detail::encode_args_size<detail::framed_record_v<OriginalArgs...>>(write_buffer, write_begin + total_size);
    }

    // Fold here to avoid instantiating a separate encode() for each shared signature.
    auto const& sizes = cache;
    QUILL_MAYBE_UNUSED uint32_t cache_index{0};
    (Codec<detail::remove_cvref_t<OriginalArgs>>::encode(write_buffer, sizes, cache_index,
                                                         static_cast<OriginalArgs&&>(fmt_args)),
     ...);

    QUILL_ASSERT_WITH_FMT(
      total_size == static_cast<size_t>(write_buffer - write_begin),
      "Encoded bytes mismatch in _write_record(): total_size=%zu, "
      "actual_encoded=%zu, msg=\"%s\"",
      total_size, static_cast<size_t>(write_buffer - write_begin),
      static_runtime_metadata ? static_runtime_metadata->fmt : macro_metadata->message_format());

    _encode_header(write_begin, macro_metadata,
                   reinterpret_cast<uintptr_t>(detail::decoder_ptr<OriginalArgs...>));

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed(macro_metadata);

    return true;
  }

  /** Encodes the metric name, label count and each label's key and value after the header. */
  template <typename TLabels>
  bool _publish_dynamic_metric(std::string_view metric_name, TLabels const& labels, double value)
  {
    QUILL_ASSERT(_valid.load(std::memory_order_acquire),
                 "Attempting to log with an invalidated logger");

    if (QUILL_UNLIKELY(metric_name.empty()))
    {
      QUILL_THROW(QuillError{"Metric name must not be empty"});
    }

    static constexpr MacroMetadata macro_metadata{
      "", "", "", nullptr, LogLevel::None, MacroMetadata::Event::DynamicMetric};

    if (QUILL_UNLIKELY(_thread_context == nullptr))
    {
      _thread_context = detail::get_local_thread_context<frontend_options_t>();
    }

    detail::ThreadContext* const thread_context = _thread_context;
    auto& size_cache = thread_context->get_conditional_arg_size_cache();

    size_t const label_count = labels.size();
    size_t total_size = s_header_size;
    total_size += detail::compute_encoded_size_and_cache_string_lengths(size_cache, metric_name, label_count);

    for (auto const& label : labels)
    {
      total_size += detail::compute_encoded_size_and_cache_string_lengths(
        size_cache, std::string_view{label.key}, std::string_view{label.value});
    }

    queue_t& queue = thread_context->get_spsc_queue<frontend_options_t::queue_type>();

    std::byte* const write_begin = _reserve_queue_space(queue, total_size, &macro_metadata, thread_context);

    if (QUILL_UNLIKELY(write_begin == nullptr))
    {
      return false;
    }

    std::byte* write_buffer = write_begin + s_header_size;

    detail::encode(write_buffer, size_cache, metric_name, label_count);

    for (auto const& label : labels)
    {
      detail::encode(write_buffer, size_cache, std::string_view{label.key}, std::string_view{label.value});
    }

    uint64_t value_bits;
    std::memcpy(&value_bits, &value, sizeof(value_bits));

    _encode_header(write_begin, &macro_metadata, value_bits);

    queue.finish_and_commit_write(total_size);
    _flush_after_log_statement_if_needed(&macro_metadata);

    return true;
  }

  /** The inlined log and metric paths have already dispatched runtime clocks other than TSC. */
  template <bool RuntimeClockIsTsc>
  QUILL_NODISCARD uint64_t _get_timestamp() const noexcept
  {
    if constexpr (using_runtime_clock)
    {
      if constexpr (!RuntimeClockIsTsc)
      {
        if (QUILL_UNLIKELY(_clock_source != ClockSourceType::Tsc))
        {
          return _user_clock ? _user_clock->now() : detail::get_system_time_ns();
        }
      }
      return detail::rdtsc();
    }
    else
    {
      return static_cast<clock_type const*>(_user_clock)->clock_type::now();
    }
  }

  /**
   * Reserve space in the thread's SPSC queue for a log message
   * @param queue Reference to the SPSC queue to reserve space in
   * @param total_size The total size in bytes needed for the log message
   * @param macro_metadata Metadata of the log message, used to increment failure counter if needed
   * @param thread_context The thread context, used to increment failure counter if needed
   * @return std::byte* Pointer to the reserved space in the queue, or nullptr if space cannot be allocated
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT std::byte* _reserve_queue_space(queue_t& queue, size_t total_size,
                                                                      MacroMetadata const* macro_metadata,
                                                                      detail::ThreadContext* thread_context)
  {
    std::byte* const write_buffer = queue.prepare_write(total_size);

    if (write_buffer != nullptr)
    {
      return write_buffer;
    }

    return _reserve_queue_space_when_full(queue, total_size, macro_metadata, thread_context);
  }

  /**
   * Blocks or drops, as the queue type says, when the queue has no space for a record. Not inlined:
   * it does not depend on the arguments, so the slow path of every signature calls this one copy
   */
  QUILL_NODISCARD QUILL_NOINLINE QUILL_ATTRIBUTE_COLD std::byte* _reserve_queue_space_when_full(
    queue_t& queue, size_t total_size, MacroMetadata const* macro_metadata, detail::ThreadContext* thread_context)
  {
    std::byte* write_buffer{nullptr};

    if constexpr ((frontend_options_t::queue_type == QueueType::BoundedDropping) ||
                  (frontend_options_t::queue_type == QueueType::UnboundedDropping))
    {
      if constexpr (frontend_options_t::queue_type == QueueType::UnboundedDropping)
      {
        if (QUILL_UNLIKELY(thread_context->drop_event_if_larger_than_queue(total_size, queue.producer_capacity())))
        {
          // The queue could not grow and the event does not fit in it even when empty. This
          // includes control events, whose callers would otherwise retry forever.
          return nullptr;
        }
      }

      // Not enough space to push: bump the shared failure counter for log, binary and metric
      // drops so that none silently disappears. They reuse the existing counter rather than
      // adding parallel ones; the error-notifier message reflects the combined count.
      // Internal control events (flush, mdc updates, backtrace control, logger removal) are
      // not counted: their callers retry in a loop until the event is enqueued, so a failed
      // attempt would report a phantom drop for an event that is eventually delivered
      MacroMetadata::Event const event = macro_metadata->event();
      bool const counts_as_drop = (event == MacroMetadata::Event::Log) ||
        (event == MacroMetadata::Event::LogWithRuntimeMetadataDeepCopy) ||
        (event == MacroMetadata::Event::LogWithRuntimeMetadataHybridCopy) ||
        (event == MacroMetadata::Event::LogWithRuntimeMetadataShallowCopy) ||
        (event == MacroMetadata::Event::LogWithStaticRuntimeMetadata) ||
        (event == MacroMetadata::Event::Metric) || (event == MacroMetadata::Event::DynamicMetric) ||
        (event == MacroMetadata::Event::Binary);

      if (counts_as_drop)
      {
        thread_context->increment_failure_counter();
      }
      else if constexpr (frontend_options_t::queue_type == QueueType::BoundedDropping)
      {
        if (QUILL_UNLIKELY(total_size > queue.capacity()))
        {
          QUILL_THROW(
            QuillError{"Control event size exceeds the configured bounded queue capacity: " +
                       std::to_string(total_size) + " > " + std::to_string(queue.capacity())});
        }
      }
    }
    else if constexpr ((frontend_options_t::queue_type == QueueType::BoundedBlocking) ||
                       (frontend_options_t::queue_type == QueueType::UnboundedBlocking))
    {
      if constexpr (frontend_options_t::queue_type == QueueType::BoundedBlocking)
      {
        if (QUILL_UNLIKELY(total_size > queue.capacity()))
        {
          QUILL_THROW(
            QuillError{"Logging a single message larger than the configured bounded "
                       "queue capacity is not possible.\n"
                       "Message size: " +
                       std::to_string(total_size) +
                       " bytes\n"
                       "Configured bounded queue capacity: " +
                       std::to_string(queue.capacity()) + " bytes"});
        }
      }

      if (QUILL_UNLIKELY(detail::LoggerBase::is_current_thread_backend_thread()))
      {
        // The backend is the only consumer of this queue, so waiting here would self-deadlock.
        // Do not increment the failure counter: reporting this drop through error_notifier could
        // recursively fill the same queue.
        return nullptr;
      }

      if constexpr (frontend_options_t::queue_type == QueueType::UnboundedBlocking)
      {
        if (QUILL_UNLIKELY(thread_context->drop_event_if_larger_than_queue(total_size, queue.producer_capacity())))
        {
          // The queue could not grow and the event does not fit in it even when empty, so waiting
          // for the backend to drain it would never end.
          return nullptr;
        }
      }

      // Both log and metric events bump the counter; blocked events are reported as blocking
      // occurrences, so unlike the dropping-queue branch no control-event exclusion is needed.
      (void)macro_metadata;
      thread_context->increment_failure_counter();

      bool is_retry{false};

      do
      {
        if (detail::synchronous_backend().load(std::memory_order_acquire))
        {
          // The caller still needs the argument sizes that it has cached, and a sink that logs on
          // this thread meanwhile uses the same cache
          SizeCacheVector& size_cache = thread_context->get_conditional_arg_size_cache();
          SizeCacheVector saved_size_cache;
          saved_size_cache.append_bytes(size_cache.data(),
                                        size_cache.size() * sizeof(SizeCacheVector::value_type));

          detail::LoggerBase::run_synchronous_backend(is_retry);
          is_retry = true;

          size_cache.clear();
          size_cache.append_bytes(saved_size_cache.data(),
                                  saved_size_cache.size() * sizeof(SizeCacheVector::value_type));
        }
        else if constexpr (frontend_options_t::blocking_queue_retry_interval_ns > 0)
        {
          detail::sleep_for_ns(frontend_options_t::blocking_queue_retry_interval_ns);
        }

        // not enough space to push to queue, keep trying
        write_buffer = queue.prepare_write(total_size);
      } while (write_buffer == nullptr);
    }

    return write_buffer;
  }

  /**
   * Applies BackendOptions::synchronous, or else the per-logger immediate-flush policy, after a
   * record has been committed.
   *
   * Backend callbacks are allowed to log, but the backend thread cannot wait for itself to process
   * a flush event. In that case the message remains queued and is processed after the callback
   * returns to the backend loop.
   */
  QUILL_ATTRIBUTE_HOT inline void _flush_after_log_statement_if_needed(MacroMetadata const* macro_metadata = nullptr)
  {
    if constexpr (!frontend_options_t::enable_immediate_flush)
    {
      return;
    }

    uint64_t const flush_policy = _flush_policy.load(std::memory_order_relaxed);
    if (QUILL_LIKELY(flush_policy == 0))
    {
      return;
    }

    _flush_after_log_statement(flush_policy, macro_metadata);
  }

  /**
   * With BackendOptions::synchronous, runs the backend. Otherwise counts the log statement and
   * flushes when the threshold is reached.
   *
   * It only runs with that option or after set_immediate_flush(), a debugging aid, so it is cold
   * and out of line. The check above is inlined into every log statement, and inlining this code
   * with it made every call site larger and slower to compile, e.g. 83 of the 321 bytes of a
   * LOG_INFO with two ints on MSVC /O2.
   */
  QUILL_NOINLINE QUILL_ATTRIBUTE_COLD void _flush_after_log_statement(uint64_t flush_policy,
                                                                      MacroMetadata const* macro_metadata)
  {
    if (flush_policy & synchronous_flush)
    {
      // Unlike flush_log(), this does not wait when another thread stops the backend meanwhile
      detail::LoggerBase::run_synchronous_backend();
      return;
    }

    // Runtime-metadata calls always log and omit metadata here. Other callers supply metadata
    // so control events cannot trigger recursive flushing.
    if (macro_metadata && (macro_metadata->event() != MacroMetadata::Event::Log) &&
        (macro_metadata->event() != MacroMetadata::Event::LogWithStaticRuntimeMetadata))
    {
      return;
    }

    uint32_t const threshold = static_cast<uint32_t>(flush_policy);

    if (threshold == 1)
    {
      if (QUILL_LIKELY(!detail::LoggerBase::is_current_thread_backend_thread()))
      {
        this->flush_log();
      }
      return;
    }

    uint32_t message_count = _messages_since_last_flush.fetch_add(1, std::memory_order_relaxed) + 1;
    while (message_count >= threshold)
    {
      // Only the thread that successfully resets the counter is allowed to flush.
      if (_messages_since_last_flush.compare_exchange_weak(
            message_count, 0, std::memory_order_relaxed, std::memory_order_relaxed))
      {
        if (QUILL_LIKELY(!detail::LoggerBase::is_current_thread_backend_thread()))
        {
          this->flush_log();
        }
        return;
      }
    }
  }

  /**
   * Writes the four header words after the arguments, just before the queue commit. Store the
   * decoder (or metric value) before reading the clock so it need not survive a clock call.
   */
  template <bool RuntimeClockIsTsc = false>
  QUILL_ATTRIBUTE_HOT void _encode_header(std::byte* record, MacroMetadata const* macro_metadata,
                                          uint64_t decoder) const noexcept
  {
    uint64_t const metadata = reinterpret_cast<uintptr_t>(macro_metadata);
    uint64_t const logger_address = reinterpret_cast<uintptr_t>(this);
    std::memcpy(record + (3 * sizeof(uint64_t)), &decoder, sizeof(decoder));

    uint64_t const timestamp = _get_timestamp<RuntimeClockIsTsc>();
    std::memcpy(record, &timestamp, sizeof(timestamp));
    std::memcpy(record + sizeof(uint64_t), &metadata, sizeof(metadata));
    std::memcpy(record + (2 * sizeof(uint64_t)), &logger_address, sizeof(logger_address));
  }

private:
  /**
   * The calling thread's context, cached for each FrontendOptions specialization: the first use of
   * one on a thread gets it from get_local_thread_context(), which checks the thread's options
   */
  static inline QUILL_THREAD_LOCAL detail::ThreadContext* _thread_context = nullptr;
};

using Logger = LoggerImpl<FrontendOptions>;

QUILL_END_EXPORT

#if defined(_WIN32) && defined(_MSC_VER)
  #pragma warning(pop)
#endif

QUILL_END_NAMESPACE
