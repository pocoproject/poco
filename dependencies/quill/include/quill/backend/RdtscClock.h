/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/ChronoTimeUtils.h"
#include "quill/core/Common.h"
#include "quill/core/Rdtsc.h"
#include "quill/core/ThreadPrimitives.h"

#ifndef QUILL_MODULE
  #include <array>
  #include <atomic>
  #include <chrono>
  #include <cstdint>
  #include <limits>
  #include <utility>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(push)
  #pragma warning(disable : 4324)
#endif

/**
 * Converts tsc ticks to nanoseconds since epoch
 */
class RdtscClock
{
public:
  /**
   * A static class that calculates the rdtsc ticks per second
   */
  class RdtscTicks
  {
  public:
    QUILL_NODISCARD QUILL_EXPORT static inline RdtscTicks& instance()
    {
      static RdtscTicks inst;
      return inst;
    }

    /***/
    QUILL_NODISCARD double ns_per_tick() const noexcept { return _ns_per_tick; }

    /**
     * @param interval_ns how long to measure, on the processors that do not tell the rate
     * @return the nanoseconds of a tick
     */
    QUILL_NODISCARD static double measure(QUILL_MAYBE_UNUSED uint64_t interval_ns)
    {
#if defined(__aarch64__)
      // On AArch64 the generic timer frequency is exposed directly
      uint64_t freq;
      __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
      // freq is typically exactly 24000000, 50000000, or 1000000000 depending on the SoC
      return 1e9 / static_cast<double>(freq);
#elif defined(_MSC_VER) && defined(_M_ARM64)
      // CNTFRQ_EL0, read through MSVC's intrinsic as rdtsc() reads CNTVCT_EL0
      uint64_t const freq = static_cast<uint64_t>(_ReadStatusReg(ARM64_SYSREG(3, 3, 14, 0, 0)));
      return 1e9 / static_cast<double>(freq);
#elif (defined(__ARM_ARCH) && !defined(_MSC_VER)) || defined(_M_ARM) || defined(_M_ARM64) ||       \
  defined(__PPC64__) || defined(__PPC__)
      // rdtsc() reads the steady clock in nanoseconds here, see Rdtsc.h
      return 1.0;
#else
      // Measure the tick rate against the steady clock between two points. Each point takes the
      // tightest of several rdtsc/clock/rdtsc reads, so preemption between the points does not
      // affect the result; RdtscClock refines the rate at each resync.
      auto const sample = []()
      {
        constexpr uint32_t attempts{8};
        uint64_t best_lag{(std::numeric_limits<uint64_t>::max)()};
        std::pair<uint64_t, uint64_t> best_sample{};

        for (uint32_t attempt = 0; attempt < attempts; ++attempt)
        {
          uint64_t const beg_tsc = rdtsc();
          uint64_t const steady_ns = detail::get_steady_time_ns();
          uint64_t const end_tsc = rdtsc();

          if ((end_tsc - beg_tsc) < best_lag)
          {
            best_lag = end_tsc - beg_tsc;
            best_sample = {steady_ns, beg_tsc + ((end_tsc - beg_tsc) / 2u)};
          }
        }

        return best_sample;
      };

      auto const begin = sample();

      if (interval_ns >= 1'000'000)
      {
        // A shorter sleep can take over 10 ms on some platforms
        detail::sleep_for_ns(interval_ns);
      }

      auto end = sample();

      while ((end.first - begin.first) < interval_ns)
      {
        // a sleep can wake up early on some platforms
        end = sample();
      }

      return static_cast<double>(end.first - begin.first) / static_cast<double>(end.second - begin.second);
#endif
    }

  private:
    /**
     * Constructor
     */
    RdtscTicks() : _ns_per_tick(measure(10'000'000)) {}

    double _ns_per_tick;
  };

  /***/
  explicit RdtscClock(std::chrono::nanoseconds resync_interval)
    : _ns_per_tick(RdtscTicks::instance().ns_per_tick())
  {
    reconfigure(resync_interval);
  }

  /**
   * Reconfigures the resync interval and publishes a fresh clock snapshot.
   * This is a single-backend-writer operation and may run concurrently with
   * time_since_epoch_safe().
   */
  void reconfigure(std::chrono::nanoseconds resync_interval) noexcept
  {
    double const calc_value = static_cast<double>(resync_interval.count()) / _ns_per_tick;

    // Check for overflow and negative values
    if (calc_value >= static_cast<double>((std::numeric_limits<int64_t>::max)()) || calc_value < 0)
    {
      _resync_interval_ticks = (std::numeric_limits<int64_t>::max)();
    }
    else
    {
      _resync_interval_ticks = static_cast<int64_t>(calc_value);
    }

    resync(_ticks_of(resync_lag_ns));
  }

  /***/
  uint64_t time_since_epoch(uint64_t rdtsc_value) const noexcept
  {
    // should only get called by the backend thread

    // get the current index, this is only safe to call from the thread that is doing the resync
    auto index = _version.load(std::memory_order_relaxed) & (_base.size() - 1);

    // Unsigned subtraction + int64_t cast: a stale rdtsc_value yields a small negative
    // diff, producing a wall time slightly in the past. This is intentional.
    auto const diff =
      static_cast<int64_t>(rdtsc_value - _base[index].base_tsc.load(std::memory_order_relaxed));

    // we need to sync after we calculated otherwise base_tsc value will be ahead of passed tsc value
    if (diff > _resync_interval_ticks)
    {
      resync(_ticks_of(resync_lag_ns));
      index = _version.load(std::memory_order_relaxed) & (_base.size() - 1);
    }

    return _convert(_base[index], rdtsc_value);
  }

  /***/
  uint64_t time_since_epoch_safe(uint64_t rdtsc_value) const noexcept
  {
    // thread-safe, can be called by anyone
    // this function won't resync as it can be called by anyone and only a single thread resyncs
    uint32_t version;
    uint64_t wall_ts;

    do
    {
      version = _version.load(std::memory_order_acquire);

      // The base is loaded with acquire, so that the second load of the version stays after it
      wall_ts = _convert(_base[version & (_base.size() - 1)], rdtsc_value, std::memory_order_acquire);
    } while (version != _version.load(std::memory_order_relaxed));

    return wall_ts;
  }

  /** The system time and the counter at the same moment */
  struct SystemTimeTsc
  {
    int64_t wall_time{0};
    uint64_t tsc{0};
  };

  /** As below, but always reads the system clock. Thread-safe */
  QUILL_NODISCARD static uint64_t system_time_at(uint64_t rdtsc_value) noexcept
  {
    SystemTimeTsc base;
    return system_time_at(rdtsc_value, base);
  }

  /**
   * Converts a value for BackendOptions::synchronous: adds the ticks since the last read of the
   * system clock, or subtracts the ones before it. The rate of the ticks is measured in 100 us and
   * not in 10 ms, and is only good for as long, so the system clock is read again after 100 us.
   * @param base the last read of the system clock, updated here
   */
  QUILL_NODISCARD static uint64_t system_time_at(uint64_t rdtsc_value, SystemTimeTsc& base) noexcept
  {
    constexpr int64_t interval_ns{100'000};
    static double const ns_per_tick{RdtscTicks::measure(static_cast<uint64_t>(interval_ns))};

    auto const ns_since_base = [rdtsc_value, &base]()
    {
      auto const ticks = static_cast<int64_t>(rdtsc_value - base.tsc);
      return static_cast<int64_t>(static_cast<double>(ticks) * ns_per_tick);
    };

    int64_t ns = ns_since_base();

    if ((ns > interval_ns) || (ns < -interval_ns))
    {
      // A read that an interrupt stretches would set the time of the record back
      base = _read_system_time(static_cast<uint32_t>(accurate_lag_ns / ns_per_tick));
      ns = ns_since_base();
    }

    return static_cast<uint64_t>(base.wall_time + ns);
  }

  /**
   * Resyncs while the backend is idle, when there is time for a more accurate base than the one
   * from the logging path.
   */
  void resync_when_idle() const noexcept { resync(_ticks_of(accurate_lag_ns)); }

  /** Publishes a new base. See _read_system_time() for `lag` */
  void resync(uint32_t lag) const noexcept
  {
    SystemTimeTsc const now = _read_system_time(lag);
    BaseTimeTsc const& current = _base[_version.load(std::memory_order_relaxed) & (_base.size() - 1)];
    _publish(now.wall_time, now.tsc, _refined_ns_per_tick(current, now.wall_time, now.tsc));
  }

protected:
  /**
   * Reads the system clock until a read takes at most `lag` ticks, up to 4 times, as an interrupt
   * can stretch a read. If every read is slow, e.g. on an emulated machine, returns the shortest
   * one: it is off by a part of the time that it took, while a clock without a resync drifts.
   */
  QUILL_NODISCARD static SystemTimeTsc _read_system_time(uint32_t lag) noexcept
  {
    constexpr uint8_t max_attempts{4};

    SystemTimeTsc shortest_read;
    uint64_t shortest_ticks{(std::numeric_limits<uint64_t>::max)()};

    for (uint8_t attempt = 0; attempt < max_attempts; ++attempt)
    {
      uint64_t const beg = rdtsc();
      // we force convert to nanoseconds because the precision of system_clock::time-point is not portable across platforms.
      auto const wall_time = static_cast<int64_t>(detail::get_system_time_ns());
      uint64_t const end = rdtsc();
      uint64_t const ticks = end - beg;

      if (ticks < shortest_ticks)
      {
        shortest_ticks = ticks;
        shortest_read = {wall_time, _fast_average(beg, end)};
      }

      if (ticks <= lag)
      {
        break;
      }
    }

    return shortest_read;
  }

  struct BaseTimeTsc
  {
    BaseTimeTsc() = default;
    std::atomic<int64_t> base_time{0};  /**< Get the initial base time in nanoseconds from epoch */
    std::atomic<uint64_t> base_tsc{0};  /**< Get the initial base tsc time */
    std::atomic<double> ns_per_tick{0}; /**< Tick rate used from this base */
  };

  /**
   * Publishes a base for time_since_epoch_safe(), in the slot that the current version does not
   * use. Called by the backend thread only.
   */
  void _publish(int64_t base_time, uint64_t base_tsc, double ns_per_tick) const noexcept
  {
    auto const index = (_version.load(std::memory_order_relaxed) + 1) & (_base.size() - 1);

    // The slot was the one of the version before the current one, and a reader that loaded that
    // version can still be reading it. The stores are ordered after the increment that ended that
    // version: a reader that sees one of them then also finds the version changed, and reads again.
    // GCC does not support a fence in place of them with -fsanitize=thread
    _base[index].base_time.store(base_time, std::memory_order_release);
    _base[index].base_tsc.store(base_tsc, std::memory_order_release);
    _base[index].ns_per_tick.store(ns_per_tick, std::memory_order_release);
    _version.fetch_add(1, std::memory_order_release);
  }

  /** Converts a tick value using a published base; the caller ensures the base is consistent */
  QUILL_NODISCARD static uint64_t _convert(BaseTimeTsc const& base, uint64_t rdtsc_value,
                                           std::memory_order order = std::memory_order_relaxed) noexcept
  {
    auto const diff = static_cast<int64_t>(rdtsc_value - base.base_tsc.load(order));
    return static_cast<uint64_t>(base.base_time.load(order) +
                                 static_cast<int64_t>(static_cast<double>(diff) * base.ns_per_tick.load(order)));
  }

  /**
   * The startup rate is measured over a few milliseconds and the wall clock is NTP-disciplined,
   * so a fixed rate drifts from the wall clock and each resync steps the time, possibly backwards.
   * Re-derive the rate from the previous base. Keep the previous rate when the interval is too
   * short to be accurate, or when the result is implausible, e.g. after the wall clock was stepped.
   * Without a previous base to measure from, use the startup rate.
   */
  QUILL_NODISCARD double _refined_ns_per_tick(BaseTimeTsc const& previous, int64_t wall_time, uint64_t tsc) const noexcept
  {
    double const previous_ns_per_tick = previous.ns_per_tick.load(std::memory_order_relaxed);
    uint64_t const previous_tsc = previous.base_tsc.load(std::memory_order_relaxed);
    int64_t const previous_time = previous.base_time.load(std::memory_order_relaxed);

    if (!(previous_ns_per_tick > 0.0) || (tsc <= previous_tsc))
    {
      return _ns_per_tick;
    }

    constexpr double min_refinement_interval_ns{100'000'000}; // 100 ms
    constexpr double max_deviation{500e-6};                   // 500 ppm from the startup rate

    double const elapsed_ticks = static_cast<double>(tsc - previous_tsc);

    if ((elapsed_ticks * _ns_per_tick) < min_refinement_interval_ns)
    {
      return previous_ns_per_tick;
    }

    double const measured = static_cast<double>(wall_time - previous_time) / elapsed_ticks;
    double const deviation = (measured / _ns_per_tick) - 1.0;

    return ((deviation > max_deviation) || (deviation < -max_deviation)) ? previous_ns_per_tick : measured;
  }

  /***/
  QUILL_NODISCARD static uint64_t _fast_average(uint64_t x, uint64_t y) noexcept
  {
    return (x & y) + ((x ^ y) >> 1);
  }

  /**
   * @return the ticks of the counter in `nanoseconds`. The time that reading the system clock
   * may take is the same for every counter, while their ticks differ: a 24 MHz ARM generic timer
   * has one in the time that an x86 TSC has over a hundred
   */
  QUILL_NODISCARD uint32_t _ticks_of(uint32_t nanoseconds) const noexcept
  {
    return static_cast<uint32_t>(static_cast<double>(nanoseconds) / _ns_per_tick);
  }

protected:
  /** Reads of the system clock that take longer are repeated, for a resync from the logging path */
  static constexpr uint32_t resync_lag_ns{16'000};
  /** The same, when the time has to be accurate */
  static constexpr uint32_t accurate_lag_ns{800};
  int64_t _resync_interval_ticks{0};
  double _ns_per_tick{0};

  alignas(QUILL_CACHE_LINE_ALIGNED) mutable std::atomic<uint32_t> _version{0};
  mutable std::array<BaseTimeTsc, 2> _base{};
};

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(pop)
#endif

} // namespace detail

QUILL_END_NAMESPACE
