/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/ClockSource.h" // IWYU pragma: export
#include "quill/core/Common.h"      // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * Frontend options are expressed as a traits type.
 *
 * Custom options must derive from FrontendOptions and redeclare only the members that change.
 * New members added to FrontendOptions are then inherited automatically unless the derived type
 * explicitly overrides them.
 *
 * @note Several FrontendOptions specializations can coexist in an application, but each thread
 *       must use one of them: every logger used on a thread writes to the thread's one queue,
 *       created with the FrontendOptions of its first use. Using other FrontendOptions values on
 *       that thread throws QuillError.
 *
 * @code
 * struct CustomFrontendOptions : FrontendOptions
 * {
 *   static constexpr QueueType queue_type = QueueType::BoundedDropping;
 *   static constexpr size_t initial_queue_capacity = 256u * 1024u;
 * };
 * @endcode
 */
struct FrontendOptions
{
  /**
   * Select frontend clock dispatch. ClockSource preserves per-logger runtime clock selection.
   * To call a UserClockSource implementation directly, set clock_type to that class and pass
   * ClockSource::custom(clock) when creating a logger. The object must outlive the last use of its loggers.
   * The class must not inherit UserClockSource virtually: the first log statement would not compile.
   */
  using clock_type = ClockSource;

  /**
   * Compile in support for Logger::set_immediate_flush() and BackendOptions::synchronous. false
   * removes both from the loggers with these options, with the check that they need in each log
   * call. Explicit flush_log() calls and internal control events remain available.
   */
  static constexpr bool enable_immediate_flush = true;

  /**
   * Set to false to skip the logger's level check for text macros governed by
   * QUILL_COMPILE_ACTIVE_LOG_LEVEL and for binary writes. Macro-free functions, dynamic macros
   * and backtrace macros always check the logger's level.
   */
  static constexpr bool check_runtime_log_level = true;

  /**
   * Each frontend thread has its own queue, which can be configured with various options:
   * - UnboundedBlocking: Starts with initial_queue_capacity and reallocates up to unbounded_queue_max_capacity, then blocks.
   * - UnboundedDropping: Starts with initial_queue_capacity and reallocates up to unbounded_queue_max_capacity, then drops log messages.
   *   Both unbounded types also block or drop when a reallocation fails, e.g. when out of memory.
   *   A record larger than the current queue, MDC updates included, is dropped and counted then.
   * - BoundedBlocking: Starts with initial_queue_capacity and never reallocates; blocks when the
   *   limit is reached. A single message larger than the fixed queue capacity cannot fit and fails
   *   instead of blocking forever.
   * - BoundedDropping: Starts with initial_queue_capacity and never reallocates; drops log messages when the limit is reached.
   *
   * By default, the library uses an UnboundedBlocking queue, which starts with initial_queue_capacity.
   */
  static constexpr QueueType queue_type = QueueType::UnboundedBlocking;

  /**
   * Initial capacity of the queue.
   */
  static constexpr size_t initial_queue_capacity = 128u * 1024u; // 128 KiB

  /**
   * Interval for retrying when using BoundedBlocking or UnboundedBlocking.
   * Applicable only when using BoundedBlocking or UnboundedBlocking.
   * On Linux a sleep cannot be shorter than the timer granularity, so any non-zero value waits at
   * least about 50 us. On Windows an interval below 1 ms yields until it has passed, as Sleep()
   * cannot wait less than the system timer tick. 0 retries without sleeping.
   */
  static constexpr uint32_t blocking_queue_retry_interval_ns = 800;

  /**
   * Maximum capacity for unbounded queues (UnboundedBlocking, UnboundedDropping).
   * This defines the maximum size to which the queue can grow before blocking or dropping messages.
   * The value is rounded up to the next power of two and must be greater than or equal to
   * initial_queue_capacity.
   */
  static constexpr size_t unbounded_queue_max_capacity = 2ull * 1024u * 1024u * 1024u; // 2 GiB

  /**
   * Enables huge pages on the frontend queues to reduce TLB misses. Available only for Linux.
   */
  static constexpr HugePagesPolicy huge_pages_policy = HugePagesPolicy::Never;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
