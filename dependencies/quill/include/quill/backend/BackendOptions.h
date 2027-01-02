/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/LogLevel.h" // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <array>
  #include <chrono>
  #include <cstdint>
  #include <cstdio>
  #include <functional>
  #include <string>
  #include <vector>
#endif

#if defined(__MINGW32__)
  #ifndef QUILL_MODULE
    #include <iostream>
  #endif
#endif

#if !defined(_WIN32)
  #include <signal.h>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
inline void backend_options_default_error_notifier(std::string const& error_message)
{
#if !defined(__MINGW32__)
  std::fprintf(stderr, "%s\n", error_message.data());
#else
  // fprintf crashes on mingw gcc 13 for unknown reason
  std::cerr << error_message.data() << "\n";
#endif
}

inline bool backend_options_default_check_printable_char(char c) noexcept
{
  return (c >= ' ' && c <= '~') || (static_cast<unsigned char>(c) >= 0x80) || (c == '\n') ||
    (c == '\t') || (c == '\r');
}

/**
 * Every signal except those that the thread causes itself, e.g. SIGSEGV or SIGPIPE, and SIGPROF,
 * see BackendOptions::blocked_signals
 */
inline std::vector<int> backend_options_default_blocked_signals()
{
  std::vector<int> blocked_signals;

#if !defined(_WIN32)
  sigset_t signal_set;
  sigfillset(&signal_set);
  sigdelset(&signal_set, SIGSEGV);
  sigdelset(&signal_set, SIGFPE);
  sigdelset(&signal_set, SIGILL);
  #if defined(SIGBUS)
  sigdelset(&signal_set, SIGBUS);
  #endif
  #if defined(SIGTRAP)
  sigdelset(&signal_set, SIGTRAP);
  #endif
  #if defined(SIGSYS)
  sigdelset(&signal_set, SIGSYS);
  #endif
  sigdelset(&signal_set, SIGPIPE);
  #if defined(SIGXFSZ)
  sigdelset(&signal_set, SIGXFSZ);
  #endif
  #if defined(SIGPROF)
  sigdelset(&signal_set, SIGPROF);
  #endif

  int max_signal{NSIG - 1};
  #if defined(SIGRTMAX)
  // NSIG leaves out the real-time signals on some platforms, e.g. FreeBSD
  if (SIGRTMAX > max_signal)
  {
    max_signal = SIGRTMAX;
  }
  #endif

  for (int signal_number = 1; signal_number <= max_signal; ++signal_number)
  {
    if (sigismember(&signal_set, signal_number) == 1)
    {
      blocked_signals.push_back(signal_number);
    }
  }
#endif

  return blocked_signals;
}
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * The text of PatternFormatter's `%(mdc)`: prefix, then each field as its key, key_value_separator
 * and value, with field_separator between fields, then suffix. Each string is written as it is and
 * can be empty. The defaults render " [request_id: 42, user: alice]".
 */
struct MdcFormat
{
  std::string prefix{" ["};
  std::string key_value_separator{": "};
  std::string field_separator{", "};
  std::string suffix{"]"};
};

/**
 * @brief Configuration options for the backend.
 *
 * This struct defines settings for the backend thread. It is an aggregate, so in C++20 it can be
 * initialised with designated initializers, e.g. `BackendOptions{.thread_name = "backend"}`.
 */
struct BackendOptions
{
  /**
   * The name assigned to the backend, visible during thread naming queries (e.g.,
   * pthread_getname_np) or in the debugger. A name that is longer than the operating system
   * keeps is truncated: to 15 bytes on Linux and the BSDs, and to 63 bytes on macOS.
   */
  std::string thread_name = "QuillBackend";

  /**
   * With a sleep_duration of 0 the backend does not sleep. If enabled, the backend will yield
   * when there is no remaining work, potentially reducing the OS scheduler priority for the
   * backend, instead of waiting for spin_wait_duration.
   * This option is effective only when sleep_duration is set to 0.
   */
  bool enable_yield_when_idle = false;

  /**
   * Specifies the duration the backend sleeps if there is no remaining work to process in the
   * queues. Durations above 24 hours are treated as 24 hours. To sleep until woken, use a long
   * duration and call Backend::notify().
   *
   * The default is 500 us, and 10 ms on Android, where each wake-up of an idle device costs
   * battery. A record logged while the backend sleeps reaches the sinks when it wakes up.
   *
   * On Linux each sleep also lasts up to the timer slack of the backend thread, 50 us by default.
   * The backend thread inherits the timer slack of the thread that calls Backend::start(), which
   * prctl(PR_SET_TIMERSLACK) can lower beforehand. On Windows a sleep shorter than the timer
   * tick, about 15.6 ms by default, lasts until the next tick, unless the process raises the timer
   * resolution with timeBeginPeriod(), which with MinGW still leaves about 11 ms. A sleep_duration
   * of 0 avoids the sleep.
   */
#if defined(__ANDROID__)
  std::chrono::nanoseconds sleep_duration = std::chrono::milliseconds{10};
#else
  std::chrono::nanoseconds sleep_duration = std::chrono::microseconds{500};
#endif

  /**
   * The backend pops all log messages from the frontend queues and buffers them in a
   * local ring buffer queue as transit events. The transit_event_buffer is unbounded, starting with
   * a customizable initial capacity (in items, not bytes) and will reallocate up to
   * transit_events_hard_limit. The backend will use a separate transit_event_buffer for each
   * frontend thread. The capacity is rounded up to the next power of two and the rounded value
   * must not exceed transit_events_hard_limit.
   */
  uint32_t transit_event_buffer_initial_capacity = 256;

  /**
   * The backend gives priority to reading messages from the frontend queues of all
   * the hot threads and temporarily buffers them as transit events.
   *
   * The backend normally writes one transit event before reading the frontend queues again.
   * Reaching this soft limit starts batch processing, so a busy frontend does not delay events
   * that are already buffered. A batch can continue on subsequent polls below the soft limit.
   *
   * An ordinary scan reads up to one queue capacity per thread, finishing the last record.
   * The number of buffered events can therefore exceed transit_events_soft_limit. After a read
   * of only MDC updates, a recheck can span several queue nodes to find the first event.
   *
   * @note This number represents a limit across the messages received from ALL frontend threads.
   *       It does not need to be a power of two, and must not exceed transit_events_hard_limit. A
   *       value of zero is normalized to one.
   */
  size_t transit_events_soft_limit = 8192;

  /**
   * The backend gives priority to reading messages from the frontend queues and temporarily
   * buffers them.
   *
   * Without a limit, the backend could keep buffering the messages of a thread that keeps
   * logging, e.g. in a loop, faster than it writes them.
   *
   * This limit is the maximum size of the backend event buffer of a frontend thread. When reached,
   * the backend stops reading that thread's queue until there is space available in the buffer.
   * The records that do not fit wait in the queue, so while the backend falls behind a lower limit
   * makes an unbounded queue grow sooner and a bounded queue block or drop records sooner.
   *
   * @note This number represents a limit PER frontend thread. It must be a power of two. A value
   *       of zero is normalized to one.
   */
  size_t transit_events_hard_limit = 16'384;

  /**
   * The backend reads each thread's queue and selects the buffered record with the lowest
   * timestamp. While it reads one queue, another thread can publish an earlier record to
   * a queue the backend has already checked.
   *
   * With a nonzero grace period, the backend samples wall time before scanning the queues.
   * It subtracts the grace period, in microseconds, to get a cutoff. Newer records wait in
   * their queues to give earlier records time to arrive.
   *
   * The backend checks deferred records again on the next poll. If a queue head stays ahead
   * of the cutoff, it becomes eligible after one grace period of steady time from its first
   * observation. In a single-event poll, it still waits if the earliest deferred queue head
   * precedes it by at most one grace period. A larger backward clock step can reorder
   * closely timed records.
   *
   * When a poll finds nothing to write because the records in the queues wait for the grace
   * period, and no MDC read needs to continue, the backend thread sleeps for the grace period, or
   * for `sleep_duration` if that is shorter, before it checks the queues again. When the grace
   * period stops a batch, the next poll first tries a single event and sleeps only if that event
   * waits as well. With a `sleep_duration` of 0 it checks them again without a pause. A poll that
   * finds older records writes them instead, so a record can wait in one queue while the backend
   * writes a backlog from another.
   *
   * The backend skips the grace period when draining for shutdown or a signal handler.
   * User clocks that return `TimestampType::EpochNanoseconds` keep their own timeline and
   * always bypass the grace period.
   *
   * The frontend timestamps a record after reserving queue space and encoding its arguments.
   * If the thread is preempted for longer than the grace period between that clock read and
   * the queue commit, the backend may have already written newer records.
   *
   * If regular output records arrive out of timestamp order, `error_notifier` suggests a larger
   * grace period based on the observed difference. Another message is emitted only when the
   * suggestion increases. User clocks that return `TimestampType::EpochNanoseconds` are excluded
   * from the comparison, and a difference of a second or more is taken for a clock that was set back.
   *
   * A grace period of zero disables both the delay and the notification. The notification is
   * also suppressed when `ensure_monotonic_output_timestamps` corrects the output.
   *
   * - 0μs: Fastest processing, may process messages out of timestamp order
   * - 1-5μs: Good default - minimal delay, occasional reordering possible
   * - 10-20μs: Better ordering when threads have different queue arrival timing
   * - 100μs+: Stricter ordering, but risk of SPSC queue filling up at high throughput logging
   *
   * This compensates for timing differences in when threads push to their queues,
   * not for timestamp accuracy itself. The backend also assumes timestamps within a single
   * frontend queue are normally non-decreasing; if a wall clock or user-provided clock moves
   * backwards, `ensure_monotonic_output_timestamps` can correct regular output records.
   *
   * `log_timestamp_ordering_grace_period` is the first line of defense: it delays reading newer
   * queue entries so older timestamped events from other frontend threads have time to arrive.
   * `ensure_monotonic_output_timestamps` is the optional final correction: if an older timestamped
   * regular record still reaches the output stage, it can adjust that record's sink-visible
   * timestamp instead of letting output time move backwards.
   */
  std::chrono::microseconds log_timestamp_ordering_grace_period{5};

  /**
   * Ensures sink-visible timestamps for regular log, metric and binary records do not move
   * backwards.
   *
   * If such a record selected for output has a timestamp lower than the last
   * corrected output timestamp, the backend adjusts it to `last_timestamp + 1` nanosecond before
   * formatting, filtering, and writing it to sinks. This is useful when a delayed frontend event
   * escapes the configured grace period or when a clock source moves backwards.
   *
   * Backtrace records are excluded because they intentionally preserve the timestamp from when the
   * backtrace log was captured, even though they are emitted later. Control events such as flush,
   * logger removal, backtrace setup/flush, and MDC changes are also excluded because they are not
   * written as output records.
   *
   * The records of loggers whose user clock returns `TimestampType::EpochNanoseconds` are kept in
   * order among themselves and are not compared with those of the other loggers, so that e.g. a
   * simulation keeps its own timeline next to loggers that use wall time.
   *
   * This option changes the timestamp displayed in the output for corrected records. It does not
   * affect frontend timestamp capture or the timestamp used to select the next cached event for
   * processing.
   *
   * This option complements `log_timestamp_ordering_grace_period`. The grace period keeps eligible
   * queue entries back for a bounded amount of time to preserve original timestamps when possible.
   * This option only applies later, after an event has been selected for output, and only when that
   * event would otherwise move sink-visible time backwards.
   */
  bool ensure_monotonic_output_timestamps = false;

  /**
   * When this option is enabled and the application is terminating, the backend worker thread
   * will not exit until all the frontend queues are empty.
   *
   * This assumes frontend threads stop logging before backend shutdown begins. A few trailing log
   * statements may still drain successfully, but you should not rely on that behavior. Sustained
   * concurrent logging while `Backend::stop()` is draining the frontend queues, especially logging
   * in a loop from another thread, can prevent the backend from exiting because the queues may
   * never become empty.
   *
   * When this option is disabled, the backend flushes the sinks and exits without draining the
   * remaining queued and cached records. They remain pending and can be processed after a later
   * Backend::start(); they are lost if the process exits first.
   */
  bool wait_for_queues_to_empty_before_exit = true;

  /**
   * Pins the backend to the specified CPUs.
   *
   * By default, the backend is not pinned to any CPU unless values are specified.
   * It is recommended to pin the backend to shared non-critical CPUs. Log calls are fastest when
   * the backend shares an L3 cache with the threads that log, see also evict_queue_from_cpu_cache.
   *
   * @note A failure to apply the affinity is reported through `error_notifier`; in
   *       QUILL_NO_EXCEPTIONS builds it invokes the fatal error path instead.
   * @note On macOS, only the first entry is used because the platform does not expose a per-core
   *       affinity API equivalent to Linux/Windows CPU masks. Apple Silicon does not support the
   *       affinity policy at all, so leave this option empty there.
   * @note On Windows, CPU IDs are relative to the backend thread's current processor group
   *       because this option uses SetThreadAffinityMask. Leave this empty and use a custom
   *       backend-thread hook if your application needs group-aware affinity.
   */
  std::vector<uint16_t> cpu_affinity{};

  /**
   * The backend may encounter exceptions that cannot be caught within user threads.
   * In such cases, the backend invokes this callback to notify the user.
   *
   * This function sets up a user error notifier to handle backend errors and notifications,
   * such as when the unbounded queue reallocates or when the bounded queue becomes full.
   *
   * To disable callback notifications, leave the function empty:
   *   backend_options.error_notifier = {};
   *
   * Disabling this callback does not suppress Quill's fallback formatting-error entries written
   * to sinks. It only disables the callback notifications themselves.
   *
   * It's safe to perform logging operations within this function (e.g., LOG_INFO(...)).
   * If the backend fills its own blocking frontend queue, additional backend-thread records are
   * dropped because waiting for the backend to consume them would self-deadlock. These drops are
   * not reported.
   * Calling logger->flush_log(), Backend::stop(), or Frontend::remove_logger_blocking() from the
   * backend thread throws QuillError because the backend cannot wait on itself. If the logger has
   * immediate flush enabled, the implicit flush is silently skipped for backend-thread log calls so
   * generic logging code reused on the backend remains safe.
   * During shutdown, diagnostics logged by the final flush and logger-removal close callbacks are drained when
   * wait_for_queues_to_empty_before_exit is enabled. Errors during that additional drain and flush
   * are reported directly to stderr instead of this callback, preventing recursive diagnostics.
   */
  std::function<void(std::string const&)> error_notifier{detail::backend_options_default_error_notifier};

  /**
   * Optional hook executed by the backend worker thread at the start of each poll iteration.
   * Any exceptions thrown are forwarded to error_notifier. Useful for thread instrumentation
   * (e.g., Tracy). Use a guard if you need a one-time action. The same backend-thread
   * flush behavior as error_notifier applies.
   */
  std::function<void()> backend_worker_on_poll_begin = {};

  /**
   * Optional hook executed by the backend worker thread at the end of each poll iteration.
   * Any exceptions thrown are forwarded to error_notifier. Useful for thread instrumentation
   * (e.g., Tracy). Use a guard if you need a one-time action. The same backend-thread
   * flush behavior as error_notifier applies.
   */
  std::function<void()> backend_worker_on_poll_end = {};

  /**
   * Applies to ClockSource::tsc() and user clocks returning TimestampType::TscTicks.
   * Clocks returning epoch nanoseconds do not use this option.
   *
   * Controls the frequency at which the backend recalculates and syncs the internal RdtscClock
   * with the system time from the system wall clock.
   * The TSC clock can drift slightly over time and is not synchronized with NTP server updates.
   *
   * Smaller values provide more accurate log timestamps at the cost of additional system clock
   * calls. Changing this value only affects the performance of the backend worker.
   */
  std::chrono::milliseconds rdtsc_resync_interval = std::chrono::milliseconds{500};

  /**
   * This option specifies the minimum time interval (in milliseconds) before the backend thread
   * flushes the output buffers (flush_sink()) for all sinks in the application.
   *
   * The backend thread will ensure that no sink is flushed more frequently than this interval.
   * `logger->flush_log()` and `Sink::set_flush_level()` override this interval and trigger an
   * immediate flush.
   *
   * However, if the backend thread is actively processing messages, flushing may occur less
   * frequently than the specified interval.
   *
   * Setting this value to 0 disables the feature, causing the backend thread to flush sinks
   * whenever there is no pending work, provided a write to the sink has occurred.
   *
   * This setting applies globally and affects all sinks in the application.
   */
  std::chrono::milliseconds sink_min_flush_interval = std::chrono::milliseconds{200};

  /**
   * This option enables a check that verifies the log message contains only printable characters
   * before forwarding it to the sinks. This adds an extra layer of safety by filtering out
   * non-printable characters from the log file. Any non-printable characters are converted to their
   * equivalent hex value.
   *
   * By default printable ASCII, `\n`, `\t`, `\r` and the bytes from 0x80, e.g. UTF-8 text, are
   * written as they are. The other ASCII control characters, e.g. the ESC of a terminal escape
   * sequence, DEL and the control characters U+0080 to U+009F of UTF-8 are escaped.
   *
   * The check runs when the statement has a string, character or custom-formatted argument, and
   * for each value that Logger::set_mdc() or Logger::scoped_mdc() sets.
   *
   * You can customize this callback to define your own range of printable characters if needed.
   * The backend calls it once for each of the 256 byte values when it starts and uses the results
   * as a lookup table, so it must depend only on its argument. A byte for which it throws is
   * treated as non-printable. A callback that accepts 0xC2 but not ESC also has U+0080 to U+009F
   * escaped: terminals can take them for escape sequences too.
   *
   * To disable this check, you can provide:
   *   std::function<bool(char c)> check_printable_char = {}
   */
  std::function<bool(char c)> check_printable_char{detail::backend_options_default_check_printable_char};

  /**
   * Holds descriptive names for various log levels used in logging operations.
   * The indices correspond to LogLevel enum values defined elsewhere in the codebase.
   * These names provide human-readable identifiers for each log level.
   */
  // This array and log_level_short_codes are initialized from an array, not from a braced list:
  // with a braced list, the nvcc of CUDA 12.0 crashes on BackendOptions{}
  std::array<std::string, LogLevelCount> log_level_descriptions = std::array<std::string, LogLevelCount>{
    "TRACE_L3", "TRACE_L2", "TRACE_L1", "DEBUG",     "INFO", "NOTICE",
    "WARNING",  "ERROR",    "CRITICAL", "BACKTRACE", "NONE"};

  /**
   * @brief Short codes or identifiers for each log level.
   *
   * Provides short codes representing each log level for compact identification and usage.
   * The indices correspond to LogLevel enum values defined elsewhere in the codebase.
   */
  std::array<std::string, LogLevelCount> log_level_short_codes = std::array<std::string, LogLevelCount>{
    "T3", "T2", "T1", "D", "I", "N", "W", "E", "C", "BT", "_"};

  /**
   * The text of PatternFormatter's `%(mdc)`, see MdcFormat. When no MDC is set, %(mdc) expands to
   * an empty string. Restarting the backend applies the new format to existing MDC fields as well.
   */
  // Not `mdc_format{}`, on which nvcc 12.0 crashes in the default argument `BackendOptions{}`
  MdcFormat mdc_format = MdcFormat{};

  /**
   * The logger whose sinks receive the messages of signal handlers, e.g. "Received signal:
   * SIGTERM": the messages of the built-in handler, and of Backend::flush_from_signal_handler(),
   * Backend::flush_from_exception_filter() and Backend::flush_from_console_handler(), which an
   * application handler can call. If the name is empty, the backend selects the first valid logger
   * that passes signal_handler_excluded_logger_substrings. If the named logger does not exist or is
   * being removed, it reports that through error_notifier and selects the first valid logger.
   */
  std::string signal_handler_logger_name{};

  /**
   * Automatic selection of the logger of the signal handler messages skips loggers whose names
   * contain any of these substrings. It always skips the loggers of CsvWriter, BinaryWriter and
   * PcapWriter. If no logger qualifies, the backend still flushes the sinks without writing the
   * messages.
   */
  std::vector<std::string> signal_handler_excluded_logger_substrings{};

  /**
   * POSIX only. The signals that the backend thread blocks, in addition to those blocked on the
   * thread that calls Backend::start(), which it inherits.
   *
   * The default blocks every signal except SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP and SIGSYS,
   * whose handlers run on the thread that causes them, SIGPIPE and SIGXFSZ, which a sink writing to
   * a closed pipe or past the file size limit raises on the backend thread, and SIGPROF, with which
   * profilers sample it. A signal sent to the process, e.g. SIGTERM, then runs its handler on
   * another thread, which can wait for the backend, see Backend::flush_from_signal_handler().
   *
   * Processes started from the backend thread, e.g. by a FileEventNotifier callback, inherit these
   * signals as blocked. An empty list leaves the backend thread with the signals it inherits.
   * Ignored on Windows, which has no signal masks, and by ManualBackendWorker, which runs on a
   * thread of the application.
   */
  // Not a braced initializer, which the nvcc of CUDA 12.0 rejects
  std::vector<int> blocked_signals = detail::backend_options_default_blocked_signals();

  /**
   * Enables a runtime check to detect multiple instances of the backend singleton.
   *
   * When mixing shared and static libraries, linkage issues can lead to multiple instances
   * of the backend singleton. This may result in multiple backend worker threads running
   * simultaneously, causing unexpected behavior or crashes.
   *
   * This issue commonly occurs on Windows when Quill is compiled as a static library and linked
   * into both a shared library and the main executable, creating separate instances. While using
   * Quill as a static library is generally recommended, in such cases, the preferred approach
   * is to have one shared library own Quill and export/import its shared symbols consistently
   * (for example, define `QUILL_DLL_EXPORT` while building that DLL and `QUILL_DLL_IMPORT`
   * in consumers on Windows).
   *
   * On Windows, this check is implemented using a named mutex, whereas on POSIX systems
   * (Linux, macOS), it uses flock() on a lock file in /tmp. Set this option to `false` to
   * disable the check, e.g. where the application must not create files in /tmp.
   */
  bool check_backend_singleton_instance = true;

  /**
   * With a sleep_duration of 0 the backend busy-waits. Each time it finds every frontend queue
   * empty, it executes the CPU pause instruction for this duration before it reads the queues
   * again. Reading the queues without a pause keeps taking their cache lines from the threads
   * that log, which then wait for those lines in their next log statements. A record logged during
   * the wait reaches the sinks up to this duration later, and Backend::notify() and Backend::stop()
   * take effect after it. 0 reads the queues again at once, and the most is 1 ms.
   * This option is effective only when sleep_duration is 0 and enable_yield_when_idle is false.
   */
  std::chrono::nanoseconds spin_wait_duration = std::chrono::microseconds{10};

  /**
   * Recommended on AMD CPUs when the backend does not share an L3 cache with the threads that log,
   * because it runs on another CPU socket, CCX or die. Log calls then wait for the core of the
   * backend to give up its copies of the queue memory it has read. With this option the backend
   * evicts that memory from the CPU caches each time it has caught up with a thread, which can make
   * bursts of log calls and large records several times faster in this placement.
   *
   * Leave it false when they share an L3 cache, where it makes log calls slower, and on Intel CPUs,
   * where a backend on the other socket costs much less and the option changes little. It has no
   * effect on CPUs other than x86-64.
   */
  bool evict_queue_from_cpu_cache = false;

  /**
   * Runs the backend without a thread: each log call formats its record, writes it to the sinks
   * and flushes them before it returns, on the calling thread. For small tools, tests and
   * debugging: a log call then takes microseconds instead of nanoseconds, and threads that log at
   * the same time wait for each other.
   *
   * Sinks, filters, formatters and error_notifier run on the threads that log, one at a time and
   * not always on the one that logged the record. They can log, but must not lock a mutex that the
   * program holds while it logs or forks, nor wait for another thread that logs. Nothing runs
   * while no thread logs, e.g. Sink::run_periodic_tasks().
   *
   * It applies to every logger, except those whose FrontendOptions set enable_immediate_flush to
   * false. ClockSource::tsc() then has the time of the system clock, without the 10 ms calibration
   * of the TSC. The options that configure the thread and its idle waits, the poll hooks,
   * evict_queue_from_cpu_cache, log_timestamp_ordering_grace_period, rdtsc_resync_interval and
   * sink_min_flush_interval have no effect. Backend::stop() and another Backend::start() change the
   * mode while the program runs. ManualBackendWorker ignores it.
   */
  bool synchronous = false;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
