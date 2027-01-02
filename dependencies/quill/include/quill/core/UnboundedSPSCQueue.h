/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/BoundedSPSCQueue.h"
#include "quill/core/Common.h"
#include "quill/core/MathUtilities.h"
#include "quill/core/QuillError.h"

#ifndef QUILL_MODULE
  #include <atomic>
  #include <cstddef>
  #include <new>
  #include <string>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(push)
  #pragma warning(disable : 4324)
#endif

/**
 * A single-producer single-consumer FIFO circular buffer
 *
 * The buffer allows producing and consuming objects
 *
 * Production is wait free.
 *
 * When the internal circular buffer becomes full a new one will be created and the production
 * will continue in the new buffer.
 *
 * Consumption is wait free. If no data is available a special value is returned. If a new
 * buffer is created from the producer the consumer first consumes everything in the old
 * buffer and then moves to the new buffer.
 */
class UnboundedSPSCQueue
{
private:
  /**
   * A node has a buffer and a pointer to the next node
   */
  struct Node
  {
    /**
     * Constructor
     * @param bounded_queue_capacity the capacity of the fixed buffer
     * @param huge_pages_policy enables huge pages
     */
    explicit Node(size_t bounded_queue_capacity, HugePagesPolicy huge_pages_policy)
      : bounded_queue(bounded_queue_capacity, huge_pages_policy)
    {
    }

    /** Constructs without throwing; check bounded_queue.has_storage() before using the node */
    Node(std::nothrow_t, size_t bounded_queue_capacity, HugePagesPolicy huge_pages_policy) noexcept
      : bounded_queue(std::nothrow, bounded_queue_capacity, huge_pages_policy)
    {
    }

    /** members */
    std::atomic<Node*> next{nullptr};
    BoundedSPSCQueue bounded_queue;
  };

public:
  using WriteReservation = BoundedSPSCQueue::WriteReservation;

  struct ReadResult
  {
    explicit ReadResult(std::byte* read_position) : read_pos(read_position) {}

    std::byte* read_pos;
    size_t previous_capacity{0};
    size_t new_capacity{0};
    bool allocation{false};
  };

  /**
   * Constructor
   */
  UnboundedSPSCQueue(size_t initial_bounded_queue_capacity, size_t max_capacity,
                     HugePagesPolicy huge_pages_policy = quill::HugePagesPolicy::Never)
    : _producer(new Node(initial_bounded_queue_capacity, huge_pages_policy)),
      _max_capacity(next_power_of_two(max_capacity)),
      _consumer(_producer)
  {
    _use_producer_node();
  }

  /**
   * Deleted
   */
  UnboundedSPSCQueue(UnboundedSPSCQueue const&) = delete;
  UnboundedSPSCQueue& operator=(UnboundedSPSCQueue const&) = delete;

  /**
   * Destructor
   */
  ~UnboundedSPSCQueue()
  {
    // Get the current consumer node
    Node const* current_node = _consumer;

    // Look for extra nodes to delete
    while (current_node != nullptr)
    {
      auto const to_delete = current_node;
      current_node = current_node->next;
      delete to_delete;
    }
  }

  /**
   * Reserve contiguous space for the producer without
   * making it visible to the consumer.
   * @return a valid point to the buffer
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT std::byte* prepare_write(size_t nbytes)
  {
    // Try to reserve the bounded queue
    std::byte* write_pos = _writer.prepare_write(_producer->bounded_queue, _storage, _mask, nbytes);

    if (QUILL_LIKELY(write_pos != nullptr))
    {
      return write_pos;
    }

    return _handle_full_queue(nbytes);
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT WriteReservation prepare_write_reserve_cached(size_t nbytes) noexcept
  {
    return _writer.prepare_write_reserve_cached(_storage, _mask, nbytes);
  }

  /**
   * Complement to reserve producer space that makes nbytes starting
   * from the return of reserve producer space visible to the consumer.
   */
  QUILL_ATTRIBUTE_HOT void finish_write(size_t nbytes) noexcept { _writer.finish_write(nbytes); }

  /**
   * Commit write to notify the consumer bytes are ready to read
   */
  QUILL_ATTRIBUTE_HOT void commit_write() noexcept
  {
    _writer.commit_write(_producer->bounded_queue);
  }

  /**
   * Finish and commit write as a single function
   */
  QUILL_ATTRIBUTE_HOT void finish_and_commit_write(size_t nbytes) noexcept
  {
    _writer.finish_and_commit_write(_producer->bounded_queue, nbytes);
  }

  QUILL_ATTRIBUTE_HOT void finish_and_commit_write_reservation(size_t new_writer_pos) noexcept
  {
    _writer.finish_and_commit_write_reservation(_producer->bounded_queue, new_writer_pos);
  }

  /**
   * Return the current buffer's capacity
   * @note: producer only
   * @return capacity
   */
  QUILL_NODISCARD size_t producer_capacity() const noexcept
  {
    return _producer->bounded_queue.capacity();
  }

  /**
   * Shrinks the queue if the rounded capacity is smaller than the current capacity.
   * @param capacity New target capacity.
   * @note: producer (frontend) is safe to call this - Do not call on the consumer (the backend worker)
   */
  void shrink(size_t capacity)
  {
    capacity = next_power_of_two(capacity);
    if (capacity >= _producer->bounded_queue.capacity())
    {
      return;
    }

    // Frontend writes use finish_and_commit_write*, so the old queue is already published.
    // We want to shrink the queue, we will create a new queue with a smaller size
    // the consumer will switch to the newer queue after emptying and deallocating the older queue
    auto const next_node = new Node{capacity, _producer->bounded_queue.huge_pages_policy()};

    // store the new node pointer as next in the current node
    _producer->next.store(next_node, std::memory_order_release);

    // producer is now using the next node
    _producer = next_node;
    _use_producer_node();
  }

  /**
   * Prepare to read from the buffer
   * @return the read position or nullptr, and the previous and new capacity when the reader moved
   * to a newly allocated node
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT ReadResult prepare_read()
  {
    // Each return creates the result in place. A local that only some of them return is copied
    // by MSVC, and the copy stalls on store forwarding
    std::byte* const read_pos = _consumer->bounded_queue.prepare_read();

    if (read_pos != nullptr)
    {
      return ReadResult{read_pos};
    }

    // the buffer is empty check if another buffer exists
    Node* const next_node = _consumer->next.load(std::memory_order_acquire);

    if (next_node)
    {
      return _read_next_queue(next_node);
    }

    // Queue is empty and no new queue exists
    return ReadResult{nullptr};
  }

  /**
   * Consumes the next nbytes in the buffer and frees it back
   * for the producer to reuse.
   */
  QUILL_ATTRIBUTE_HOT void finish_read(size_t nbytes) noexcept
  {
    _consumer->bounded_queue.finish_read(nbytes);
  }

  /**
   * Commit the read to indicate that the bytes are read and are now free to be reused
   */
  QUILL_ATTRIBUTE_HOT void commit_read() noexcept { _consumer->bounded_queue.commit_read(); }

  /**
   * See BoundedSPSCQueueImpl::evict_read_lines()
   * @note: consumer only
   */
  void evict_read_lines() noexcept { _consumer->bounded_queue.evict_read_lines(); }

  /**
   * Return the current buffer's capacity
   * @note: consumer only
   * @return capacity
   */
  QUILL_NODISCARD size_t capacity() const noexcept { return _consumer->bounded_queue.capacity(); }

  /**
   * @note consumer only
   * @return how many bytes were read from the queue, a count that wraps around
   */
  QUILL_NODISCARD size_t bytes_read() const noexcept
  {
    return _bytes_read_from_previous_nodes + _consumer->bounded_queue.bytes_read();
  }

  /**
   * @note consumer only
   * @return how many bytes were written to the queue, a count that wraps around
   */
  QUILL_NODISCARD size_t bytes_written() const noexcept
  {
    // Once the producer publishes a successor, the old node's byte count is final.
    // Keep the total up to the last node seen so repeated calls do not walk the whole queue.
    for (;;)
    {
      Node const* const next = _counted_node->next.load(std::memory_order_acquire);
      size_t const bytes = _bytes_before_counted_node + _counted_node->bounded_queue.bytes_written();
      if (!next)
      {
        return bytes;
      }

      _bytes_before_counted_node = bytes;
      _counted_node = next;
    }
  }

  /**
   * checks if the queue is empty
   * @note consumer only
   * @return true if empty, false otherwise
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool empty() const noexcept
  {
    return _consumer->bounded_queue.empty() && (_consumer->next.load(std::memory_order_relaxed) == nullptr);
  }

private:
  /***/
  QUILL_NODISCARD std::byte* _handle_full_queue(size_t nbytes)
  {
    // No node can hold a larger record. Rejected first, so that a new node always fits nbytes and
    // doubling the capacity up to nbytes below cannot overflow
    if (QUILL_UNLIKELY(nbytes > _max_capacity))
    {
      QUILL_THROW(
        QuillError{"Logging single messages larger than the configured maximum queue capacity "
                   "is not possible.\n"
                   "To log single messages exceeding this limit, consider increasing "
                   "FrontendOptions::unbounded_queue_max_capacity.\n"
                   "Message size: " +
                   std::to_string(nbytes) +
                   " bytes\n"
                   "Required queue capacity: " +
                   std::to_string(next_power_of_two(nbytes)) +
                   " bytes\n"
                   "Configured maximum queue capacity: " +
                   std::to_string(_max_capacity) + " bytes"});
    }

    // Then it means the queue doesn't have enough size. BoundedSPSCQueue keeps a capacity below
    // SIZE_MAX / 2, so doubling it cannot overflow
    size_t capacity = _producer->bounded_queue.capacity() * 2ull;

    while (capacity < nbytes)
    {
      capacity *= 2ull;
    }

    if (QUILL_UNLIKELY(capacity > _max_capacity))
    {
      // we reached the unbounded_queue_max_capacity we won't be allocating more
      // instead return nullptr to block or drop
      return nullptr;
    }

    // BoundedSPSCQueue rejects unsupported capacities before allocating the backing storage.
    // We failed to reserve because the queue was full, create a new node with a new queue.
    // Growing must not throw from the log call: on failure (out of memory, huge pages
    // unavailable) keep using the current node and block or drop as at the maximum capacity.
    // The std::nothrow node is also not pre-faulted, which would stall this log call.
    Node* const next_node =
      new (std::nothrow) Node{std::nothrow, capacity, _producer->bounded_queue.huge_pages_policy()};

    if (QUILL_UNLIKELY(!next_node || !next_node->bounded_queue.has_storage()))
    {
      delete next_node;
      return nullptr;
    }

    // commit previous write to the old queue before switching
    commit_write();

    // store the new node pointer as next in the current node
    _producer->next.store(next_node, std::memory_order_release);

    // producer is now using the next node
    _producer = next_node;
    _use_producer_node();

    // the new node is empty and its capacity is at least nbytes
    QUILL_ASSERT(nbytes <= _writer.reader_pos_cache_plus_capacity,
                 "the new node is smaller than nbytes in UnboundedSPSCQueue::prepare_write()");

    return _storage;
  }

  /** Makes the producer write to the node of _producer, see _writer */
  void _use_producer_node() noexcept
  {
    BoundedSPSCQueue const& bounded_queue = _producer->bounded_queue;
    _storage = bounded_queue.storage();
    _mask = bounded_queue.mask();
    _writer = bounded_queue.writer();
  }

  /***/
  QUILL_NODISCARD ReadResult _read_next_queue(Node* next_node)
  {
    // a new buffer was added by the producer, this happens only when we have allocated a new queue

    // try the existing buffer once more
    ReadResult read_result{_consumer->bounded_queue.prepare_read()};

    if (read_result.read_pos)
    {
      return read_result;
    }

    // Switch to the new buffer for reading
    // commit the previous reads before deleting the queue
    _consumer->bounded_queue.commit_read();

    // switch to the new buffer, existing one is deleted
    auto const previous_capacity = _consumer->bounded_queue.capacity();
    _bytes_read_from_previous_nodes += _consumer->bounded_queue.bytes_read();

    // The reader can pass the last node seen by bytes_written() between calls.
    if (_counted_node == _consumer)
    {
      _counted_node = next_node;
      _bytes_before_counted_node = _bytes_read_from_previous_nodes;
    }

    delete _consumer;

    _consumer = next_node;
    read_result.read_pos = _consumer->bounded_queue.prepare_read();

    // we switched to a new here, so we store the capacity info to return it
    read_result.allocation = true;
    read_result.new_capacity = _consumer->bounded_queue.capacity();
    read_result.previous_capacity = previous_capacity;

    return read_result;
  }

private:
  // The producer fields fit on either of the two cache lines before _consumer.
  // Using the second line reduced cache misses on Linux, but increased burst latency on Windows.
#if !defined(_WIN32)
  std::byte _producer_padding[QUILL_CACHE_LINE_SIZE];
  static_assert(sizeof(_producer_padding) + QUILL_CACHE_LINE_SIZE <= QUILL_CACHE_LINE_ALIGNED,
                "Leave a full cache line for the producer before the consumer");
#endif

  // Keep the cached storage, mask and writer together so a reservation does not have to
  // follow _producer to the current node. All four fields still have short offsets on x86.
  // Keep _mask away from the write position: with -O2, GCC 14 reads two adjacent operands of an
  // operation as one vector, and waits for the previous call's store to the write position.
  Node* _producer{nullptr};
  size_t _mask{0};
  std::byte* _storage{nullptr};
  BoundedSPSCQueue::Writer _writer;
  size_t _max_capacity; /**< producer only, to grow */
  alignas(QUILL_CACHE_LINE_ALIGNED) Node* _consumer{nullptr};
  size_t _bytes_read_from_previous_nodes{0};    /**< consumer only */
  mutable Node const* _counted_node{_consumer}; /**< consumer only, see bytes_written() */
  mutable size_t _bytes_before_counted_node{0};
};

#if defined(_WIN32) && defined(_MSC_VER) && !defined(__GNUC__)
  #pragma warning(pop)
#endif

} // namespace detail

QUILL_END_NAMESPACE
