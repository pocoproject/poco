/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
#endif

#if defined(QUILL_ENABLE_ASSERTIONS) || !defined(NDEBUG)

  #ifndef QUILL_MODULE
    #include <cstdio>
    #include <cstdlib>
  #endif

#endif

#if !defined(QUILL_ASSERT)
  #if defined(QUILL_ENABLE_ASSERTIONS) || !defined(NDEBUG)
    #define QUILL_ASSERT(expr, msg)                                                                \
      do                                                                                           \
      {                                                                                            \
        if QUILL_UNLIKELY (!(expr))                                                                \
        {                                                                                          \
          std::fprintf(stderr, "Quill assertion failed: %s, file %s, line %d. %s\n", #expr,        \
                       __FILE__, __LINE__, msg);                                                   \
          std::abort();                                                                            \
        }                                                                                          \
      } while (0)
  #else
    #define QUILL_ASSERT(expr, msg) ((void)0)
  #endif
#endif

#if !defined(QUILL_ASSERT_WITH_FMT)
  #if defined(QUILL_ENABLE_ASSERTIONS) || !defined(NDEBUG)
    #define QUILL_ASSERT_WITH_FMT(expr, fmt, ...)                                                  \
      do                                                                                           \
      {                                                                                            \
        if QUILL_UNLIKELY (!(expr))                                                                \
        {                                                                                          \
          char quill_assert_msg_buf[512];                                                          \
          std::snprintf(quill_assert_msg_buf, sizeof(quill_assert_msg_buf), fmt, __VA_ARGS__);     \
          std::fprintf(stderr, "Quill assertion failed: %s, file %s, line %d. %s\n", #expr,        \
                       __FILE__, __LINE__, quill_assert_msg_buf);                                  \
          std::abort();                                                                            \
        }                                                                                          \
      } while (0)
  #else
    #define QUILL_ASSERT_WITH_FMT(expr, fmt, ...) ((void)0)
  #endif
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * Cache line constants.
 *
 * Note: On FreeBSD, CACHE_LINE_SIZE is defined in a system header,
 * so we use a prefix to avoid naming conflicts.
 */
inline constexpr size_t QUILL_CACHE_LINE_SIZE{64u};
inline constexpr size_t QUILL_CACHE_LINE_ALIGNED{2 * QUILL_CACHE_LINE_SIZE};
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * Enum to select a queue type
 */
enum class QueueType : uint8_t
{
  UnboundedBlocking,
  UnboundedDropping,
  BoundedBlocking,
  BoundedDropping
};

/**
 * Enum to select a timezone
 */
enum class Timezone : uint8_t
{
  LocalTime,
  GmtTime
};

/**
 * Enum to indicate why a sink flush was requested
 */
enum class SinkFlushReason : uint8_t
{
  Periodic,   /**< Backend idle/maintenance flush. */
  Explicit,   /**< Explicit flush requested through logger->flush_log(). */
  Final,      /**< Final flush requested during backend shutdown. */
  AfterRecord /**< Flush after a record: BackendOptions::synchronous, Sink::set_flush_level(). */
};

/** Runtime clock selection for a logger. */
enum class ClockSourceType : uint8_t
{
  Tsc,
  System,
  User
};

/** Representation returned by a clock's now() function. */
enum class TimestampType : uint8_t
{
  /** Raw TSC ticks. The backend converts them and orders the records like ClockSource::tsc() */
  TscTicks,

  /** Nanoseconds since the Unix epoch on the clock's own timeline, for simulated or replayed time */
  EpochNanoseconds,

  /**
   * Nanoseconds since the Unix epoch from a clock that follows real time and agrees with the system
   * clock, such as a PTP clock on UTC. The backend orders the records like ClockSource::system()
   */
  WallClockNanoseconds
};

/**
 * Enum for huge pages
 */
enum class HugePagesPolicy : uint8_t
{
  Never,  // Do not use huge pages
  Always, // Use 2 MiB huge pages, fail if unavailable
  Try     // Try 2 MiB huge pages, but fall back to normal pages if unavailable
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
