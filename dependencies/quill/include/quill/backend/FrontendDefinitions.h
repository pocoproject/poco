/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/QuillError.h"
#include "quill/core/ThreadContextManager.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <memory>
  #include <thread>
#endif

/**
 * Definitions of frontend functions that quill/core declares, and the classes only they use. They
 * run rarely on the logging threads, and are compiled here with the backend instead of in every
 * file that logs. Reached through ThreadUtilities.h, which defines get_thread_name() that
 * they need: include that header, not this one alone
 */

QUILL_BEGIN_NAMESPACE

namespace detail
{
/** @return the context of the calling thread, nullptr when it has none. For fork(), see BackendWorker */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED QUILL_MODULE_INLINE ThreadContext*& current_thread_context() noexcept
{
  static QUILL_THREAD_LOCAL ThreadContext* thread_context{nullptr};
  return thread_context;
}

/**
 * @return true once the calling thread has given up its context while it finishes. It still uses
 * that context when it logs from the destructor of another thread-local object
 */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED QUILL_MODULE_INLINE bool& finishing_thread_flag() noexcept
{
  static QUILL_THREAD_LOCAL bool is_finishing{false};
  return is_finishing;
}

/**
 * The thread that is expected to call exit(), which destroys the static objects: the one that
 * constructs them, normally the main thread, or in a child process the one that called fork().
 * Visible, as an executable and its shared libraries use the same variable
 */
QUILL_VISIBILITY_DEFAULT QUILL_MODULE_INLINE std::atomic<std::thread::id> exit_thread_id{
  std::this_thread::get_id()};

class ScopedThreadContext
{
public:
  /***/
  explicit ScopedThreadContext(FrontendOptionsValues const& frontend_options)
    : _thread_context(std::make_shared<ThreadContext>(
        frontend_options.queue_type, frontend_options.initial_queue_capacity,
        frontend_options.unbounded_queue_max_capacity, frontend_options.huge_pages_policy))
  {
    // One thread context per thread: only get_scoped_thread_context_impl() creates this object
    ThreadContextManager::instance().register_thread_context(_thread_context);
    current_thread_context() = _thread_context.get();
  }

  /***/
  ScopedThreadContext(ScopedThreadContext const&) = delete;
  ScopedThreadContext& operator=(ScopedThreadContext const&) = delete;

  /***/
  ~ScopedThreadContext() noexcept
  {
    if (_thread_id == exit_thread_id.load(std::memory_order_relaxed))
    {
      // The static objects are destroyed after this object, and can log in their destructors.
      // Only once: when a thread that loaded a plugin finishes, a new thread can get its id
      exit_thread_id.store(std::thread::id{}, std::memory_order_relaxed);
      return;
    }

    // This destructor will get called when the thread that created this wrapper stops
    // we will only invalidate the thread context
    // The backend thread will empty an invalidated ThreadContext and then remove it from
    // the ThreadContextManager
    // Count retirement before publishing invalidity: the backend may remove it immediately.
    current_thread_context() = nullptr;
    finishing_thread_flag() = true;
    ThreadContextManager::instance().add_invalid_thread_context();
    _thread_context->mark_invalid();
  }

private:
  /**<
   * This could be unique_ptr but the thread context of main thread that owns
   * ThreadContextManager can be destructed last even after the logger singleton destruction
   * so we use shared_ptr */
  std::shared_ptr<ThreadContext> _thread_context;
  std::thread::id _thread_id{std::this_thread::get_id()}; /**< MinGW gives a finishing thread a new id */
};

// Inline definitions let an executable and a startup-linked shared library share the local
// statics. MSVC cannot link an exported inline function with a class-type thread_local.

/** Declared in quill/core/ThreadContextManager.h */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED QUILL_MODULE_INLINE ThreadContext* get_scoped_thread_context_impl(
  FrontendOptionsValues const& frontend_options)
{
  // Not read from scoped_thread_context, as a static object can log after its destructor has run
  static QUILL_THREAD_LOCAL ThreadContext* thread_context;
  static QUILL_THREAD_LOCAL FrontendOptionsValues thread_frontend_options;

  if (!thread_context)
  {
    thread_local ScopedThreadContext const scoped_thread_context{frontend_options};
    thread_context = current_thread_context();
    thread_frontend_options = frontend_options;
  }

  // Every logger a thread uses writes to its one queue, created with the options of the first use
  bool const same_frontend_options = thread_frontend_options == frontend_options;

  if (QUILL_UNLIKELY(!same_frontend_options))
  {
    QUILL_THROW(
      QuillError{"This thread already uses other FrontendOptions values. Each thread "
                 "must use one FrontendOptions specialization."});
  }

  return thread_context;
}

/** Declared in quill/core/ThreadContextManager.h */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED QUILL_MODULE_INLINE bool& backend_thread_flag() noexcept
{
  static QUILL_THREAD_LOCAL bool is_backend_thread{false};
  return is_backend_thread;
}

/** Declared in quill/core/ThreadContextManager.h */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED QUILL_MODULE_INLINE std::atomic<bool>& backend_running_flag() noexcept
{
  static std::atomic<bool> is_backend_running{false};
  return is_backend_running;
}

/** Declared in quill/core/ThreadContextManager.h */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED QUILL_MODULE_INLINE std::atomic<RunBackendFunction>& synchronous_backend() noexcept
{
  static std::atomic<RunBackendFunction> run_backend{nullptr};
  return run_backend;
}
} // namespace detail

QUILL_END_NAMESPACE
