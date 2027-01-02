/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/backend/BackendManager.h"
#include "quill/core/Attributes.h"
#include "quill/core/QuillError.h" // IWYU pragma: export
#include "quill/core/Rdtsc.h"

#ifndef QUILL_MODULE
  #include <chrono>
  #include <cstdint>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * @brief A utility class for accessing the Time Stamp Counter (TSC) clock used by the backend logging thread.
 *
 * This class provides access to the TSC clock maintained by the backend logging thread,
 * allowing for synchronized timestamp retrieval.
 *
 * Other threads can obtain timestamps synchronized with the TSC clock of the backend logging
 * thread, ensuring synchronization with log statement timestamps.
 *
 * now() falls back to the system clock until the backend TSC clock is initialized by a log
 * using ClockSource::tsc() or a user clock that returns TimestampType::TscTicks.
 *
 * With BackendOptions::synchronous the time comes from the system clock, and to_time_point() works
 * from Backend::start() on.
 *
 * @note For more accurate timestamps, consider reducing `rdtsc_resync_interval` in `BackendOptions`.
 * @note All methods of the class are thread-safe.
 */
class BackendTscClock
{
public:
  class RdtscVal
  {
  public:
    RdtscVal(RdtscVal const& other) = default;
    RdtscVal(RdtscVal&& other) noexcept = default;
    RdtscVal& operator=(RdtscVal const& other) = default;
    RdtscVal& operator=(RdtscVal&& other) noexcept = default;

    QUILL_NODISCARD QUILL_ATTRIBUTE_HOT uint64_t value() const noexcept { return _value; }

  private:
    RdtscVal() noexcept : _value(detail::rdtsc()) {}
    friend BackendTscClock;

    uint64_t _value;
  };

public:
  using duration = std::chrono::nanoseconds;
  using rep = duration::rep;
  using period = duration::period;
  using time_point = std::chrono::time_point<BackendTscClock, duration>;
  static constexpr bool is_steady = false;

  /**
   * Provides the current synchronized timestamp obtained using the TSC clock maintained by the backend logging thread.
   * @return A wall clock timestamp in nanoseconds since epoch, synchronized with the backend logging thread's TSC clock.
   * @throws QuillError if the backend TSC configuration is invalid.
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT static time_point now()
  {
    uint64_t const ts = detail::BackendManager::instance().convert_rdtsc_to_epoch_time(detail::rdtsc());

    return ts ? time_point{std::chrono::nanoseconds{ts}}
              : time_point{std::chrono::nanoseconds{
                  std::chrono::time_point_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now())
                    .time_since_epoch()
                    .count()}};
  }

  /**
   * Returns the current value of the TSC timer maintained by the backend logging thread.
   * @return The current value of the TSC timer.
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT static RdtscVal rdtsc() noexcept { return RdtscVal{}; }

  /**
   * Converts a TSC (Time Stamp Counter) value to a wall clock timestamp.
   *
   * @param rdtsc The TSC counter value
   *
   * @warning This function will return `0` if no Logger with a TSC clock source has been used.
   * The TSC clock is initialized by the backend thread when the first log statement is processed,
   * provided that a TSC-based logger is used. If the backend thread has not processed any log
   * statements, the function may return zero.
   *
   * @return The time since the Unix epoch, in nanoseconds, corresponding to the given TSC counter value.
   * @throws QuillError if the backend TSC configuration is invalid.
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT static time_point to_time_point(RdtscVal rdtsc)
  {
    return time_point{std::chrono::nanoseconds{
      detail::BackendManager::instance().convert_rdtsc_to_epoch_time(rdtsc.value())}};
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
