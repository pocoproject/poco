/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#if defined(_WIN32)
  #include "quill/core/ChronoTimeUtils.h"
  #include "quill/core/ThreadPrimitives.h"
#endif

#include "quill/core/Attributes.h"
#include "quill/core/LoggerBase.h"

#ifndef QUILL_MODULE
  #include <array>
  #include <atomic>
  #include <cstddef>
  #include <cstdint>
#endif

#if !defined(_WIN32)
  #include <errno.h>
  #include <sys/select.h>
  #include <time.h>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * The id of the backend thread with BackendOptions::synchronous, where each thread that logs runs
 * the backend. No thread has this id
 */
inline constexpr uint32_t synchronous_backend_thread_id{0xFFFF'FFFFu};

/**
 * What a signal handler, the built-in one or one of the application, shares with the backend
 * thread: its requests to write the queued records and flush the sinks, and its messages
 */
class SignalHandlerFlushContext
{
public:
  SignalHandlerFlushContext(SignalHandlerFlushContext const&) = delete;
  SignalHandlerFlushContext& operator=(SignalHandlerFlushContext const&) = delete;

  /***/
  QUILL_EXPORT static inline SignalHandlerFlushContext& instance() noexcept
  {
    static SignalHandlerFlushContext instance;
    return instance;
  }

  // The flushes that handlers have requested from the backend thread, and how many of them it
  // has served, see flush_through_backend()
  std::atomic<uint64_t> flush_requests{0};
  std::atomic<uint64_t> flush_requests_served{0};
  // The messages that wait for the backend thread to write them, see make_signal_message(), 0 for
  // a free entry. Threads can wait for theirs at the same time, see flush_with_message()
  std::array<std::atomic<uint64_t>, 4> signal_messages{};
#if !defined(_WIN32)
  // The signal that waits for its thread to raise it again, as a message, see defer_signal()
  std::atomic<uint64_t> deferred_signal{0};
#else
  // The message of a console control handler: the id of its thread, which is never 0 on Windows
  std::atomic<uint64_t> console_signal_message{0};
  // The messages of an exception filter, see flush_with_exception_message()
  std::array<std::atomic<uint64_t>, 4> exception_messages{};
  // Whether the backend thread had a logger for the last console message it served, see
  // _drain_for_signal_handler(). The console control handler then ends the program
  std::atomic<bool> console_message_has_logger{false};
  // SignalHandlerOptions::timeout_seconds. 0, no limit, without SignalHandlerOptions
  std::atomic<uint32_t> timeout_seconds{0};
#endif

private:
  SignalHandlerFlushContext() = default;
  ~SignalHandlerFlushContext() = default;
};

/** Waits in a handler, for less than a second */
inline void sleep_in_signal_handler(uint32_t nanoseconds) noexcept
{
#if !defined(_WIN32)
  // POSIX lists pselect() as async-signal-safe. A second signal can interrupt this wait
  // with EINTR, which must not overwrite the interrupted application's error.
  int const saved_errno = errno;
  timespec const wait_time{0, static_cast<long>(nanoseconds)};
  ::pselect(0, nullptr, nullptr, nullptr, &wait_time, nullptr);
  errno = saved_errno;
#else
  detail::sleep_for_ns(nanoseconds);
#endif
}

/**
 * @return true if a handler that runs on the calling thread can wait for the backend to write its
 * message. The thread that writes cannot wait for itself
 * @param thread_id the id of the calling thread
 * @param backend_thread_id the id of the backend thread, 0 without one
 */
QUILL_NODISCARD inline bool can_wait_for_backend_thread(uint32_t thread_id, uint32_t backend_thread_id) noexcept
{
  if (backend_thread_id == synchronous_backend_thread_id)
  {
    // Not read for another backend: the first use of the thread-local flag of a shared library
    // can allocate, which a handler must not
    return !LoggerBase::is_current_thread_backend_thread();
  }

  return (backend_thread_id != 0) && (backend_thread_id != thread_id);
}

/**
 * Clears `message` if it is still `written`. A message that a later handler stored is left for
 * the backend thread to write
 */
inline void clear_signal_handler_message(std::atomic<uint64_t>& message, uint64_t written) noexcept
{
  if (written != 0)
  {
    message.compare_exchange_strong(written, 0);
  }
}

/**
 * Asks the backend thread to write the records that the threads have logged, then the message of
 * the caller if any, and to flush the sinks, and waits until it has.
 *
 * The thread that runs a handler can be anywhere, e.g. inside the allocator or a log statement,
 * and when the process exits its queue is already destroyed. So it does not log and does not use
 * its queue: it stores to atomic variables and sleeps, or does the work of a synchronous backend.
 *
 * Each call takes the next request number. The backend thread serves every request taken before
 * it starts a flush, then publishes the last number it served.
 * @param message the entry where the caller stored its message, or nullptr
 * @param message_value the message, with its data, so the backend thread reads all of it at once
 * @return false if the backend stops, or is not running, before it serves the request. One that
 * stops writes the records and flushes as well. On Windows also when the time limit is reached
 */
inline bool flush_through_backend(std::atomic<uint64_t>* message = nullptr, uint64_t message_value = 0) noexcept
{
  SignalHandlerFlushContext& context = SignalHandlerFlushContext::instance();

  // After the message, so the backend thread that serves the request also sees the message
  uint64_t const request = context.flush_requests.fetch_add(1, std::memory_order_release) + 1;

  bool timed_out{false};
#if defined(_WIN32)
  uint64_t const timeout_ns = uint64_t{context.timeout_seconds.load()} * 1'000'000'000u;
  uint64_t const start_time_ns = get_steady_time_ns();
#endif

  while (true)
  {
    // Read before the served count, so a request served just before a stop still succeeds
    bool const backend_running = LoggerBase::is_backend_running();

    if (context.flush_requests_served.load(std::memory_order_acquire) >= request)
    {
      return true;
    }

    if (!backend_running || timed_out)
    {
      if (message)
      {
        clear_signal_handler_message(*message, message_value);
      }

      // The request stays counted, so the next backend serves it with one more flush
      return false;
    }

    if (!LoggerBase::run_synchronous_backend())
    {
      sleep_in_signal_handler(100'000);
    }

#if defined(_WIN32)
    // Windows has no alarm that ends the process when the backend thread cannot answer, e.g. when
    // this thread crashed in printf() and holds the lock of stdout, which a console sink needs
    timed_out = (timeout_ns != 0) && ((get_steady_time_ns() - start_time_ns) >= timeout_ns);
#endif
  }
}

/**
 * Stores `message` in a free entry of `entries` and calls flush_through_backend() with it. The
 * backend thread frees an entry once it has written its message, so a handler that waits for its
 * message never keeps another one from getting an entry, also on the same thread.
 * @return see flush_through_backend()
 */
inline bool flush_with_message(std::atomic<uint64_t>* entries, size_t entry_count, uint64_t message) noexcept
{
  size_t entry{0};
  uint64_t free_entry{0};

  while (!entries[entry].compare_exchange_strong(free_entry, message))
  {
    free_entry = 0;
    entry = (entry + 1) % entry_count;

    if (entry == 0)
    {
      if (!LoggerBase::is_backend_running())
      {
        return false;
      }

      // Every entry has a message that waits for the backend thread
      sleep_in_signal_handler(100'000);
    }
  }

  return flush_through_backend(&entries[entry], message);
}

/**
 * @return the message of `signal_number`, received on the thread `thread_id`, see
 * write_signal_handler_messages()
 * @param signal_number the signal
 * @param thread_id the thread that received it
 * @param terminates also writes that the signal terminates the program, except for SIGINT and
 * SIGTERM
 */
QUILL_NODISCARD constexpr uint64_t make_signal_message(int32_t signal_number, uint32_t thread_id, bool terminates) noexcept
{
  // The signal number in bits 32 to 62 and `terminates` in bit 63
  uint64_t const signal = static_cast<uint32_t>(signal_number) & 0x7FFF'FFFFu;
  return (static_cast<uint64_t>(terminates) << 63) | (signal << 32) | thread_id;
}

/**
 * Asks the backend thread to write the queued records, then the message of `signal_number`, and
 * waits for it, see flush_with_message()
 * @param signal_number the signal
 * @param thread_id the id of the calling thread, which the message names
 * @param terminates see make_signal_message()
 */
inline bool flush_with_signal_message(int32_t signal_number, uint32_t thread_id, bool terminates) noexcept
{
  auto& messages = SignalHandlerFlushContext::instance().signal_messages;
  return flush_with_message(messages.data(), messages.size(),
                            make_signal_message(signal_number, thread_id, terminates));
}

#if defined(_WIN32)
/**
 * Asks the backend thread to write the queued records, then that Ctrl+C or Ctrl+Break interrupted
 * the program, and waits for it, see flush_with_message()
 * @param thread_id the id of the calling thread, which the message names
 */
inline bool flush_with_console_message(uint32_t thread_id) noexcept
{
  return flush_with_message(&SignalHandlerFlushContext::instance().console_signal_message, 1, thread_id);
}

/**
 * Asks the backend thread to write the queued records, then the message of the exception
 * `exception_code`, and waits for it, see flush_with_message()
 * @param exception_code the code of the exception, e.g. EXCEPTION_ACCESS_VIOLATION
 * @param thread_id the id of the calling thread, which the message names
 */
inline bool flush_with_exception_message(uint32_t exception_code, uint32_t thread_id) noexcept
{
  // The exception code in the high half and the id of the thread in the low half
  auto& messages = SignalHandlerFlushContext::instance().exception_messages;
  return flush_with_message(messages.data(), messages.size(),
                            (static_cast<uint64_t>(exception_code) << 32) | thread_id);
}
#endif
} // namespace detail

QUILL_END_NAMESPACE
