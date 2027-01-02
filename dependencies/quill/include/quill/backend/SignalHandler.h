/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#if defined(_WIN32)
  #include "quill/core/LoggerBase.h"
#endif

#include "quill/backend/SignalHandlerFlush.h"
#include "quill/backend/ThreadUtilities.h"

#include "quill/core/Attributes.h"
#include "quill/core/QuillError.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <csignal>
  #include <cstdint>
  #include <cstdlib>
  #include <mutex>
  #include <string>
  #include <vector>
#endif

#if defined(_WIN32)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    // Mingw already defines this, so no need to redefine
    #define NOMINMAX
  #endif

  #include <windows.h>
#else
  #include <signal.h>
  #include <unistd.h>
#endif

QUILL_BEGIN_NAMESPACE

/**
 * Struct to hold options for the signal handler.
 */
QUILL_BEGIN_EXPORT

struct SignalHandlerOptions
{
  /**
   * POSIX signals whose process handlers the built-in handler replaces.
   * On Windows, Backend::start() handles only SIGABRT of this list, which abort() raises, e.g.
   * when an exception leaves a thread. Pass other CRT signals to init_signal_handler().
   */
  std::vector<int> catchable_signals{SIGTERM, SIGINT, SIGABRT, SIGFPE, SIGILL, SIGSEGV,
#if defined(SIGBUS)
                                     SIGBUS
#endif
  };

  /**
   * Limits the time that the handler takes, in seconds, so that the process also ends when the
   * backend thread cannot write the records, e.g. because the thread that crashed holds a lock
   * that a sink needs. 0 disables the limit.
   * On POSIX the handler sets up an alarm, which also limits a crash handler that was installed
   * before Backend::start(), as that one runs after the flush. 0 leaves the process SIGALRM
   * handler untouched. On Windows the handler stops waiting for the backend thread.
   */
  uint32_t timeout_seconds = 20u;
};

QUILL_END_EXPORT

namespace detail
{
#if defined(_WIN32)
using signal_handler_t = void (*)(int);
#else
using signal_handler_t = void (*)(int, siginfo_t*, void*);
#endif

/** The handler a signal had before Quill installed its own */
struct SignalHandlerRestoreEntry
{
  int signal_number;
#if defined(_WIN32)
  signal_handler_t previous_handler;
#else
  // sigaction() also preserves flags such as SA_SIGINFO, which std::signal() cannot round-trip
  struct sigaction previous_action;
#endif
};

/**
 * Installs `handler` for `signal_number` and saves the previous handler in `previous`.
 * @return false if the signal cannot be handled
 */
inline bool install_signal_handler(int signal_number, signal_handler_t handler,
                                   SignalHandlerRestoreEntry& previous) noexcept
{
  previous.signal_number = signal_number;

#if defined(_WIN32)
  previous.previous_handler = std::signal(signal_number, handler);
  return previous.previous_handler != SIG_ERR;
#else
  // Same semantics as glibc's signal(): restart interrupted calls, keep the handler installed.
  // SA_ONSTACK runs it on the alternate stack the application set with sigaltstack(), if any, so
  // that a stack overflow can be logged
  struct sigaction action{};
  action.sa_sigaction = handler;
  sigemptyset(&action.sa_mask);
  action.sa_flags = SA_RESTART | SA_ONSTACK | SA_SIGINFO;
  return ::sigaction(signal_number, &action, &previous.previous_action) == 0;
#endif
}

inline void restore_signal_handler_entries(std::vector<SignalHandlerRestoreEntry> const& previous_signal_handlers) noexcept
{
  for (auto it = previous_signal_handlers.rbegin(); it != previous_signal_handlers.rend(); ++it)
  {
#if defined(_WIN32)
    std::signal(it->signal_number, it->previous_handler);
#else
    ::sigaction(it->signal_number, &it->previous_action, nullptr);
#endif
  }
}

/***/
QUILL_NODISCARD inline bool is_synchronous_fault_signal(int signal_number) noexcept
{
  return signal_number == SIGSEGV || signal_number == SIGFPE || signal_number == SIGILL
#if defined(SIGBUS)
    || signal_number == SIGBUS
#endif
#if defined(SIGTRAP)
    || signal_number == SIGTRAP
#endif
    ;
}

/***/
class SignalHandlerContext
{
public:
  SignalHandlerContext(SignalHandlerContext const&) = delete;
  SignalHandlerContext& operator=(SignalHandlerContext const&) = delete;

  /***/
  QUILL_EXPORT static inline SignalHandlerContext& instance() noexcept
  {
    static SignalHandlerContext instance;
    return instance;
  }

  std::atomic<int32_t> signal_number{0};
  // The thread id of the thread running the handler, 0 when no thread runs it. A single word lets
  // a second signal on that thread tell, at any point, that it interrupted the handler. See
  // lock_signal_handler()
  std::atomic<uint32_t> lock{0};
  std::atomic<uint32_t> backend_thread_id{0};
  std::atomic<uint32_t> signal_handler_timeout_seconds{20};
  std::atomic<bool> should_reraise_signal{true};
  std::mutex signal_handlers_mutex;
  std::vector<SignalHandlerRestoreEntry> previous_signal_handlers{};
#if defined(_WIN32)
  // Atomic because on_exception() reads it without the mutex, e.g. while stop() restores it
  std::atomic<LPTOP_LEVEL_EXCEPTION_FILTER> previous_exception_filter{nullptr};
  // Set while on_exception() and on_console_signal() are installed, see init_exception_handler()
  void (*exception_handler_deinit_callback)() = nullptr;
  // An application filter replaced Quill's before stop() and stays installed
  bool exception_filter_replaced{false};
#endif

private:
  SignalHandlerContext() = default;
  ~SignalHandlerContext() = default;
};

/** Reinstalls the handlers the signals had before Quill installed its own */
inline void restore_signal_handlers()
{
  auto& ctx = SignalHandlerContext::instance();
  std::lock_guard<std::mutex> const lock{ctx.signal_handlers_mutex};

  restore_signal_handler_entries(ctx.previous_signal_handlers);
  ctx.previous_signal_handlers.clear();
}

#if defined(_WIN32)
/**
 * Goes on with abort() as if Quill had no handler: the handler that SIGABRT had before runs, e.g.
 * that of a crash reporter, then Windows reports the crash. raise() would only exit with code 3
 */
[[noreturn]] inline void resume_abort()
{
  #if defined(_MSC_VER)
  // A debug build has shown its message already
  _set_abort_behavior(0, _WRITE_ABORT_MSG);
  #endif

  restore_signal_handlers();
  std::abort();
}
#endif

#if !defined(_WIN32)
/**
 * Stores the signal and sets up an alarm that ends the process by redelivering it after
 * timeout_seconds, in case its handler cannot finish. 0 leaves an alarm of the application alone
 */
inline void start_signal_handler_alarm(int32_t signal_number) noexcept
{
  SignalHandlerContext::instance().signal_number.store(signal_number);

  uint32_t const timeout_seconds = SignalHandlerContext::instance().signal_handler_timeout_seconds.load();
  if (timeout_seconds != 0)
  {
    alarm(timeout_seconds);
  }
}

/**
 * With BackendOptions::synchronous, a signal sent to the process, e.g. SIGTERM, can interrupt the
 * thread that is writing a record. The thread raises it again when it has written the record, see
 * BackendWorker::run_on_calling_thread().
 * @return false for a fault, which would occur again, and while another signal waits
 */
inline bool defer_signal(int32_t signal_number, uint32_t thread_id) noexcept
{
  uint64_t no_signal{0};

  if (is_synchronous_fault_signal(signal_number) ||
      !SignalHandlerFlushContext::instance().deferred_signal.compare_exchange_strong(
        no_signal, make_signal_message(signal_number, thread_id, false)))
  {
    return false;
  }

  start_signal_handler_alarm(signal_number);
  return true;
}

/**
 * @return what a crash signal did before Quill installed its handler, e.g. ran the handler of a
 * sanitizer or of a crash reporter. The default action for any other signal, and while start() or
 * stop() changes the handlers on another thread
 */
QUILL_NODISCARD inline struct sigaction get_previous_crash_action(int32_t signal_number) noexcept
{
  struct sigaction default_action{};
  default_action.sa_handler = SIG_DFL;

  if (!is_synchronous_fault_signal(signal_number) && (signal_number != SIGABRT))
  {
    return default_action;
  }

  auto& ctx = SignalHandlerContext::instance();
  std::unique_lock<std::mutex> const lock{ctx.signal_handlers_mutex, std::try_to_lock};

  if (lock.owns_lock())
  {
    for (auto const& previous : ctx.previous_signal_handlers)
    {
      if (previous.signal_number == signal_number)
      {
        return previous.previous_action;
      }
    }
  }

  return default_action;
}

/** Unblocks a signal for the calling thread: the system blocks it while its handler runs */
inline void unblock_signal(int signal_number) noexcept
{
  sigset_t unblocked_signals;
  sigemptyset(&unblocked_signals);
  sigaddset(&unblocked_signals, signal_number);
  pthread_sigmask(SIG_UNBLOCK, &unblocked_signals, nullptr);
}

/** @return true if the action runs a handler. Without one it can still have any flags */
QUILL_NODISCARD inline bool has_handler(struct sigaction const& action) noexcept
{
  return (action.sa_handler != SIG_DFL) && (action.sa_handler != SIG_IGN);
}

/**
 * Runs the handler of `action`, if it has one, with the arguments of the signal, so that it can
 * report the address and the stack of the crash. It can end the process or return
 */
inline void run_previous_handler(struct sigaction const& action, int32_t signal_number,
                                 siginfo_t* info, void* context)
{
  if (!has_handler(action))
  {
    return;
  }

  // The system calls a handler that has both flags with the signal unblocked and reset to its
  // default action. The handler can then raise it again to end the process, as that of
  // backward-cpp does. macOS does not report SA_RESETHAND
  if (((action.sa_flags & static_cast<int>(SA_RESETHAND)) != 0) && ((action.sa_flags & SA_NODEFER) != 0))
  {
    std::signal(signal_number, SIG_DFL);
    unblock_signal(signal_number);
  }

  if ((action.sa_flags & SA_SIGINFO) != 0)
  {
    action.sa_sigaction(signal_number, info, context);
  }
  else
  {
    action.sa_handler(signal_number);
  }
}
#endif

/**
 * Lets one thread at a time run on_signal(), which uses `signal_number` and the alarm: waits while
 * another thread runs it.
 * @param thread_id the id of the calling thread
 * @return false when the calling thread runs it already, which the signal of this call interrupted
 */
inline bool lock_signal_handler(uint32_t thread_id) noexcept
{
  uint32_t const owner_id = (thread_id != 0) ? thread_id : 1;
  uint32_t expected_lock{0};

  while (!SignalHandlerContext::instance().lock.compare_exchange_strong(expected_lock, owner_id))
  {
    if (expected_lock == owner_id)
    {
      return false;
    }

    sleep_in_signal_handler(1'000'000);
    expected_lock = 0;
  }

  return true;
}

/**
 * Called when on_signal() returns and the process can continue, e.g. after a signal whose default
 * action is to ignore it, such as SIGWINCH: cancels the alarm, forgets the signal, so that a later
 * SIGALRM takes its own default action, and lets the next signal in
 */
inline void release_signal_handler() noexcept
{
#if !defined(_WIN32)
  if (SignalHandlerContext::instance().signal_handler_timeout_seconds.load() != 0)
  {
    alarm(0);
  }
#endif

  SignalHandlerContext::instance().signal_number.store(0);
  SignalHandlerContext::instance().lock.store(0);
}

/***/
#if defined(_WIN32)
inline void on_signal(int32_t signal_number)
#else
inline void on_signal(int32_t signal_number, siginfo_t* info = nullptr, void* context = nullptr)
#endif
{
  // This handler can be entered by multiple threads. Only one runs it at a time: the others wait
  // until it terminates the process, or until it returns and lets the next one in, e.g. after a
  // signal whose default action is to ignore it, such as SIGWINCH.
  uint32_t const thread_id = get_thread_id();
  uint32_t const backend_thread_id = SignalHandlerContext::instance().backend_thread_id.load();

#if defined(_WIN32)
  // Also during the final drain of Backend::stop(), which clears backend_thread_id first
  bool const is_backend_thread = LoggerBase::is_current_thread_backend_thread();
#else
  bool const is_backend_thread =
    (backend_thread_id != 0) && !can_wait_for_backend_thread(thread_id, backend_thread_id);

  if (is_backend_thread && (backend_thread_id == synchronous_backend_thread_id) &&
      defer_signal(signal_number, thread_id))
  {
    return;
  }

  // Read before waiting for the backend thread, as Backend::stop() on another thread forgets it
  struct sigaction const previous_action = get_previous_crash_action(signal_number);
#endif

  if (is_backend_thread)
  {
    // A fault on the backend thread, e.g. in a formatter or a sink, or abort(). Nothing can be
    // written: this is the thread that writes, and a thread already in the handler can be waiting
    // for it. Take the default action of the signal without waiting for the handler, on POSIX
    // after a crash reporter has reported it
#if defined(_WIN32)
  #if defined(_MSC_VER)
    // When Windows reports the crash, abort() does not exit through the C runtime, see below
    if ((signal_number == SIGABRT) && ((_set_abort_behavior(0, 0) & _CALL_REPORTFAULT) != 0))
    {
      resume_abort();
    }
  #endif

    // The default action exits through the C runtime, which waits for an exit() in progress on
    // another thread, e.g. the one whose std::atexit callback, Backend::stop(), joins this thread.
    // End the process with the exit code of the default action instead, or with 0 for a requested
    // shutdown, as on another thread
    TerminateProcess(GetCurrentProcess(), ((signal_number == SIGINT) || (signal_number == SIGTERM)) ? 0u : 3u);
#else
    if (has_handler(previous_action))
    {
      // Nothing else limits its time here
      start_signal_handler_alarm(signal_number);
      run_previous_handler(previous_action, signal_number, info, context);
    }

    std::signal(signal_number, SIG_DFL);
    std::raise(signal_number);
#endif
    return;
  }

  if (!lock_signal_handler(thread_id))
  {
    // A second signal on the thread that is already running the handler, such as a fault while
    // logging, or the trap abort() executes when SIGABRT did not end the process. On Windows
    // the CRT also runs the handler of a signal on the thread that raised it, e.g. abort() called
    // by the handler. Waiting on this thread would hang the process. Restore the default action
    // and return instead: a fault then terminates the process when it runs again, and the first
    // signal is still handled.
    std::signal(signal_number, SIG_DFL);
    return;
  }

#if !defined(_WIN32)
  // Windows does not have an alarm
  start_signal_handler_alarm(signal_number);
#endif

  bool const should_reraise_signal = SignalHandlerContext::instance().should_reraise_signal.load();

  // Logging and flushing need a running backend on another thread. On POSIX the alarm bounds the
  // wait, on Windows flush_through_backend() does
  if (backend_thread_id != 0)
  {
    flush_with_signal_message(signal_number, thread_id, should_reraise_signal);
  }

#if defined(_WIN32)
  // Windows has no termination-by-signal status, and the default action of a re-raised SIGINT or
  // SIGTERM exits with a failure code, so a requested shutdown keeps exiting successfully
  if (signal_number == SIGINT || signal_number == SIGTERM)
#else
  if ((signal_number == SIGINT || signal_number == SIGTERM) && !should_reraise_signal)
#endif
  {
    std::_Exit(EXIT_SUCCESS);
  }

  if (should_reraise_signal)
  {
#if defined(_WIN32)
    if (signal_number == SIGABRT)
    {
      resume_abort();
    }
#else
    // As on_exception() does on Windows, let a sanitizer or a crash reporter report the crash. The
    // alarm also limits its time
    run_previous_handler(previous_action, signal_number, info, context);
#endif

    // Reset to the default signal handler and re-raise the signal, even when no valid logger
    // exists. The signal must reach its default disposition so the process is reported as
    // terminated by it: shells stop a loop on Ctrl-C only when the child died from SIGINT, and the
    // OS can generate a core dump for crash signals when core dumps are enabled.
    std::signal(signal_number, SIG_DFL);
    std::raise(signal_number);

#if !defined(_WIN32)
    if (signal_number == SIGINT || signal_number == SIGTERM || signal_number == SIGHUP || signal_number == SIGQUIT)
    {
      // The kernel discards a default-action signal sent to the init process of a PID namespace,
      // such as a container entrypoint, so returning would leave the application running. Unblock
      // the signal to take its default action here. A process that survives it exits with the
      // status a shell reports for that signal.
      unblock_signal(signal_number);
      std::_Exit(128 + signal_number);
    }
#endif

    release_signal_handler();

    // On POSIX the signal is blocked while its handler is running, so raise() leaves it pending.
    // Returning restores the previous signal mask and allows the default disposition to run. Do
    // not replace this return with _Exit(), because that would suppress signal status and core dumps.
    return;
  }

  // For synchronous fault signals (SIGSEGV, SIGFPE, etc.) we must not return when re-raising is
  // disabled, because returning would re-execute the faulting instruction and loop indefinitely.
  if (is_synchronous_fault_signal(signal_number))
  {
    std::_Exit(EXIT_FAILURE);
  }

  release_signal_handler();
}
} // namespace detail

/**
 * Setups a signal handler to handle fatal signals.
 *
 * @note The handler does not log. It asks the backend thread to write its messages and to flush,
 *       see flush_through_backend(), takes a timed alarm on POSIX and re-raises the signal. It is
 *       still a best-effort crash-preservation facility: the backend thread cannot finish while
 *       the thread in the handler holds something it needs, e.g. the lock of a stream that a sink
 *       writes to. See "Handling Application Crashes" in overview.rst.
 */
#if defined(_WIN32)
namespace detail
{
/***/
inline BOOL WINAPI on_console_signal(DWORD signal)
{
  uint32_t const backend_thread_id = SignalHandlerContext::instance().backend_thread_id.load();
  uint32_t const current_thread_id = get_thread_id();
  if (!can_wait_for_backend_thread(current_thread_id, backend_thread_id))
  {
    return FALSE;
  }

  if ((signal != CTRL_C_EVENT) && (signal != CTRL_BREAK_EVENT))
  {
    // The console window is closed, the user logs off or the system shuts down. The next handler
    // ends the program
    flush_through_backend();
    return FALSE;
  }

  // The backend thread writes the queued records, also those of loggers being removed, and the
  // message to the logger it selects for the signal handler messages, as for any signal. Without
  // such a logger, the next console handler takes the event
  bool const flushed = flush_with_console_message(current_thread_id);

  if (flushed && SignalHandlerFlushContext::instance().console_message_has_logger.load(std::memory_order_relaxed))
  {
    std::_Exit(EXIT_SUCCESS);
  }

  return FALSE;
}

/***/
inline LONG WINAPI on_exception(EXCEPTION_POINTERS* exception_p)
{
  // Read first: Backend::stop() can restore the filters while this one waits for the backend thread
  LPTOP_LEVEL_EXCEPTION_FILTER const previous_filter =
    SignalHandlerContext::instance().previous_exception_filter.load();
  uint32_t const backend_thread_id = SignalHandlerContext::instance().backend_thread_id.load();
  uint32_t const current_thread_id = get_thread_id();

  // Log only when the exception is raised outside the backend thread
  if (can_wait_for_backend_thread(current_thread_id, backend_thread_id))
  {
    // The backend thread logs the exception and flushes. Windows passes valid EXCEPTION_POINTERS
    // to the installed top-level filter
    flush_with_exception_message(static_cast<uint32_t>(exception_p->ExceptionRecord->ExceptionCode),
                                 current_thread_id);
  }

  // Windows has a single top-level filter: chain to the one installed before Quill's, e.g. an
  // application crash reporter, so it still runs.
  if (previous_filter && (previous_filter != &on_exception))
  {
    return previous_filter(exception_p);
  }

  // The search goes on: a handler that catches the exception keeps the process, and the backend,
  // running, otherwise the process ends
  return EXCEPTION_CONTINUE_SEARCH;
}

/**
 * Installs Quill's exception filter. Once an application filter has replaced it, Quill's filter is
 * only reached when an application filter forwards to it: installing it on top again could make
 * the two forward to each other.
 */
inline void install_exception_filter(SignalHandlerContext& ctx) noexcept
{
  if (!ctx.exception_filter_replaced)
  {
    ctx.previous_exception_filter.store(::SetUnhandledExceptionFilter(on_exception));
  }
}

/**
 * Restores Quill's predecessor. A filter the application installed after Quill's stays installed,
 * and Quill's filter keeps forwarding to its predecessor in case that filter forwards to it.
 */
inline void restore_exception_filter(SignalHandlerContext& ctx) noexcept
{
  if (ctx.exception_filter_replaced)
  {
    return;
  }

  // Win32 exposes a swap but no compare-and-exchange. The application must serialize
  // filter installation with Quill's start and stop operations.
  LPTOP_LEVEL_EXCEPTION_FILTER const previous = ctx.previous_exception_filter.load();
  LPTOP_LEVEL_EXCEPTION_FILTER const current = ::SetUnhandledExceptionFilter(previous);

  if ((current == &on_exception) || (current == previous))
  {
    ctx.previous_exception_filter.store(nullptr);
    return;
  }

  ::SetUnhandledExceptionFilter(current);
  ctx.exception_filter_replaced = true;
}

/** Removes what init_exception_handler() installed, if it did */
inline void deinit_exception_handler()
{
  auto& ctx = detail::SignalHandlerContext::instance();
  std::lock_guard<std::mutex> const lock{ctx.signal_handlers_mutex};

  if (!ctx.exception_handler_deinit_callback)
  {
    return;
  }

  SetConsoleCtrlHandler(on_console_signal, FALSE);
  restore_exception_filter(ctx);
  ctx.exception_handler_deinit_callback = nullptr;
}

/***/
inline void init_exception_handler()
{
  auto& ctx = detail::SignalHandlerContext::instance();
  std::lock_guard<std::mutex> const lock{ctx.signal_handlers_mutex};

  install_exception_filter(ctx);

  if (!SetConsoleCtrlHandler(on_console_signal, TRUE))
  {
    restore_exception_filter(ctx);
    QUILL_THROW(QuillError{"Failed to call SetConsoleCtrlHandler"});
  }

  // Backend::stop() calls this function, not its own copy: when a shared library started the
  // backend, a copy in another module would not find the handlers by their addresses
  ctx.exception_handler_deinit_callback = &deinit_exception_handler;
}
} // namespace detail

// MSVC reports C1605 when a Release module importer compiles this initializer inline.
QUILL_BEGIN_EXPORT

/**
 * Installs the Windows CRT signal handlers. With the MSVC CRT, SIGTERM, SIGINT and SIGABRT
 * are process-wide. Install SIGFPE, SIGILL and SIGSEGV on each application thread that needs
 * them. Backend::start() with SignalHandlerOptions installs the handler of SIGABRT itself.
 * Do not call this function from the backend worker thread.
 * @param catchable_signals the CRT signals to handle
 */
QUILL_MODULE_INLINE void init_signal_handler(std::vector<int> const& catchable_signals = std::vector<int>{
                                               SIGTERM, SIGINT, SIGABRT, SIGFPE, SIGILL, SIGSEGV})
{
  auto& ctx = detail::SignalHandlerContext::instance();
  std::lock_guard<std::mutex> const lock{ctx.signal_handlers_mutex};

  std::vector<detail::SignalHandlerRestoreEntry> installed_signal_handlers;
  installed_signal_handlers.reserve(catchable_signals.size());

  for (auto const& catchable_signal : catchable_signals)
  {
    // setup a signal handler per signal in the array
    detail::SignalHandlerRestoreEntry previous{};
    if (!detail::install_signal_handler(catchable_signal, detail::on_signal, previous))
    {
      detail::restore_signal_handler_entries(installed_signal_handlers);
      QUILL_THROW(QuillError{"Failed to setup signal handler for signal: " + std::to_string(catchable_signal)});
    }

    installed_signal_handlers.push_back(previous);
  }

  // This is called on each thread that needs CRT signal handling. Keep the handler a signal had
  // before Quill's first installation, not Quill's own handler from an earlier call.
  for (auto const& installed : installed_signal_handlers)
  {
    bool already_saved{false};
    for (auto const& saved : ctx.previous_signal_handlers)
    {
      already_saved = already_saved || (saved.signal_number == installed.signal_number);
    }

    if (!already_saved)
    {
      ctx.previous_signal_handlers.push_back(installed);
    }
  }
}

QUILL_END_EXPORT

#else
namespace detail
{
/***/
inline void on_alarm(int32_t signal_number, siginfo_t* = nullptr, void* = nullptr)
{
  // The alarm can interrupt the original handler, which still blocks its own signal.
  // A returning handler can clear its number concurrently. Take one snapshot and use the
  // delivered alarm itself when no handler owns it.
  int const recorded_signal = SignalHandlerContext::instance().signal_number.load();
  int const original_signal = recorded_signal != 0 ? recorded_signal : signal_number;
  std::signal(original_signal, SIG_DFL);
  unblock_signal(original_signal);
  std::raise(original_signal);

  // The kernel discards that signal for the init process of a PID namespace, such as a container
  // entrypoint. End the process with the status a shell reports for the signal.
  std::_Exit(128 + original_signal);
}

/***/
inline void init_signal_handler(std::vector<int> const& catchable_signals)
{
  auto& ctx = SignalHandlerContext::instance();
  std::lock_guard<std::mutex> const lock{ctx.signal_handlers_mutex};

  // A child process of fork() has the handlers of its parent when it starts its own backend. Put
  // back what was there before them, except for a signal the child has set itself
  for (auto it = ctx.previous_signal_handlers.rbegin(); it != ctx.previous_signal_handlers.rend(); ++it)
  {
    struct sigaction current{};
    ::sigaction(it->signal_number, nullptr, &current);

    if (((current.sa_flags & SA_SIGINFO) != 0) &&
        ((current.sa_sigaction == on_signal) || (current.sa_sigaction == on_alarm)))
    {
      ::sigaction(it->signal_number, &it->previous_action, nullptr);
    }
  }

  ctx.previous_signal_handlers.clear();

  std::vector<SignalHandlerRestoreEntry> previous_signal_handlers;
  previous_signal_handlers.reserve(catchable_signals.size() + 1);

  auto install = [&previous_signal_handlers](int signal_number, signal_handler_t handler)
  {
    SignalHandlerRestoreEntry previous{};
    if (!install_signal_handler(signal_number, handler, previous))
    {
      restore_signal_handler_entries(previous_signal_handlers);
      QUILL_THROW(QuillError{"Failed to setup signal handler for signal: " + std::to_string(signal_number)});
    }

    previous_signal_handlers.push_back(previous);
  };

  for (auto const& catchable_signal : catchable_signals)
  {
    if (catchable_signal == SIGALRM)
    {
      restore_signal_handler_entries(previous_signal_handlers);
      QUILL_THROW(QuillError{"SIGALRM can not be part of catchable_signals."});
    }

    install(catchable_signal, on_signal);
  }

  // The alarm only bounds a handler that hangs; with no timeout, keep the application's SIGALRM
  // handler
  if (ctx.signal_handler_timeout_seconds.load() != 0)
  {
    install(SIGALRM, on_alarm);
  }

  ctx.previous_signal_handlers.swap(previous_signal_handlers);
}

} // namespace detail
#endif

QUILL_END_NAMESPACE
