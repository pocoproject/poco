//
// AsyncNotificationCenter.cpp
//
// Library: Foundation
// Package: Notifications
// Module:  AsyncNotificationCenter
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AsyncNotificationCenter.h"

#include "Poco/AbstractObserver.h"
#include "Poco/ErrorHandler.h"
#include <algorithm>
#include <exception>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

namespace Poco {


AsyncNotificationCenter::AsyncNotificationCenter(AsyncMode mode):
	AsyncNotificationCenter(mode, defaultWorkersCount())
{
}


AsyncNotificationCenter::AsyncNotificationCenter(AsyncMode mode, std::size_t workersCount, DispatchMode dispatch):
	_mode(mode),
	_workersCount(workersCount),
	_dispatch(dispatch)
{
	poco_assert (mode == AsyncMode::ENQUEUE || workersCount > 0);

	start();
}


AsyncNotificationCenter::~AsyncNotificationCenter()
{
	try
	{
		stop();
		// While the members that a handler of an AsyncObserver can use still exist.
		clear();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


std::size_t AsyncNotificationCenter::defaultWorkersCount()
{
	unsigned int cores = std::thread::hardware_concurrency();
	if (cores <= 2)       return 2;
	else if (cores <= 4)  return 3;
	else if (cores <= 8)  return 4;
	else                  return 6;
}


void AsyncNotificationCenter::postNotification(Notification::Ptr pNotification)
{
	if (_mode == AsyncMode::ENQUEUE || _mode == AsyncMode::BOTH)
	{
		if (_queueStopped.load(std::memory_order_relaxed)) return;
		_nq.enqueueNotification(std::move(pNotification));
		// stop() can have emptied the queue since the first test.
		if (_queueStopped.load(std::memory_order_relaxed)) _nq.clear();
	}
	else
	{
		// Notification enqueue is synchronous
		notifyObservers(pNotification);
	}
}


int AsyncNotificationCenter::backlog() const
{
	// In the order in which a notification moves: one that moves on meanwhile is still counted.
	std::size_t count = static_cast<std::size_t>(_nq.size());
	count += _batchRemaining.load(std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(_listsMutex);
		for (const auto& [pObserver, queue]: _lists)
			count += pendingCount(queue);
	}
	count += static_cast<std::size_t>(NotificationCenter::backlog());
	return static_cast<int>(std::min<std::size_t>(count, std::numeric_limits<int>::max()));
}


std::vector<NotificationResult> AsyncNotificationCenter::synchronousDispatch(Notification::Ptr pNotification)
{
	poco_check_ptr (pNotification);

	auto observers = observersToNotify(pNotification);
	if (observers.empty())
		return {};

	std::vector<NotificationResult> results;
	results.reserve(observers.size());
	for (auto& o : observers)
	{
		if (!o->acceptsSync())
			continue;

		results.push_back(o->notifySync(pNotification));
	}

	return results;
}


void AsyncNotificationCenter::notifyObservers(Notification::Ptr& pNotification)
{
	poco_check_ptr (pNotification);

	if (_mode == AsyncMode::NOTIFY || _mode == AsyncMode::BOTH)
	{
		ObserverList observers;
		bool anyReady {false};
		{
			std::lock_guard<std::mutex> lock(_listsMutex);
			if (_stopping)
				return;
			// Under _listsMutex: observerRemoved() cannot erase an entry in between.
			observers = observersToNotify(pNotification);
			for (const auto& pObserver: observers)
			{
				ObserverQueue& queue = _lists[pObserver];
				queue.pending.push_back(pNotification);
				if (!queue.scheduled)
				{
					_ready.push_back(pObserver);
					queue.scheduled = true;
					anyReady = true;
				}
			}
		}
		// A worker that takes an observer wakes the next one.
		if (anyReady) _readyCondition.notify_one();
		return;
	}

	for (const auto& pObserver: observersToNotify(pNotification))
		notifyObserver(*pObserver, pNotification);
}


void AsyncNotificationCenter::notifyObserver(const AbstractObserver& observer, Notification::Ptr& pNotification)
{
	const auto threshold = _slowHandlerThreshold.load(std::memory_order_relaxed);
	std::chrono::steady_clock::time_point startTime;
	if (threshold != NO_THRESHOLD)
		startTime = std::chrono::steady_clock::now();

	std::exception_ptr pException;
	try
	{
		observer.notify(pNotification);
	}
	catch (...)
	{
		pException = std::current_exception();
	}
	std::chrono::steady_clock::duration elapsed {};
	if (threshold != NO_THRESHOLD)
		elapsed = std::chrono::steady_clock::now() - startTime;

	if (pException != nullptr)
		Poco::ErrorHandler::handle(pException);

	if (threshold == NO_THRESHOLD || elapsed <= threshold)
		return;
	try
	{
		const HandlerEvent event {.observerName = observer.getName(), .pNotification = pNotification, .elapsed = elapsed, .failed = pException != nullptr};
		slowHandler.notify(this, event);
	}
	catch (...)
	{
		Poco::ErrorHandler::handle(std::current_exception());
	}
}


void AsyncNotificationCenter::setSlowHandlerThreshold(std::optional<std::chrono::steady_clock::duration> threshold)
{
	poco_assert (!threshold.has_value() || threshold->count() >= 0);
	_slowHandlerThreshold.store(threshold.value_or(NO_THRESHOLD), std::memory_order_relaxed);
}


std::optional<std::chrono::steady_clock::duration> AsyncNotificationCenter::getSlowHandlerThreshold() const
{
	const auto threshold = _slowHandlerThreshold.load(std::memory_order_relaxed);
	if (threshold == NO_THRESHOLD)
		return std::nullopt;
	return threshold;
}


std::vector<AsyncNotificationCenter::ObserverStatus> AsyncNotificationCenter::observerStatus() const
{
	std::vector<ObserverStatus> status;
	std::lock_guard<std::mutex> lock(_listsMutex);
	status.reserve(_lists.size());
	for (const auto& [pObserver, queue]: _lists)
		status.push_back({.name = pObserver->getName(), .pending = pendingCount(queue), .running = queue.running});
	return status;
}


void AsyncNotificationCenter::start()
{
	try
	{
		if (_mode == AsyncMode::ENQUEUE || _mode == AsyncMode::BOTH)
			_enqueueThread.startFunc([this] { dequeue(); });

		if (_mode == AsyncMode::NOTIFY || _mode == AsyncMode::BOTH)
		{
			// Not std::jthread: a Poco::Thread has ThreadLocal storage and is Thread::current().
			for (std::size_t i {0}; i < _workersCount; ++i)
				_workers.emplace_back().startFunc([this] { dispatchNotifications(); });
		}
	}
	catch (...)
	{
		// Ends the threads that already run.
		stop();
		throw;
	}
}


void AsyncNotificationCenter::stop()
{
	{
		std::lock_guard<std::mutex> lock(_listsMutex);
		_stopping = true;
	}
	_readyCondition.notify_all();

	if (_mode == AsyncMode::ENQUEUE || _mode == AsyncMode::BOTH)
	{
		_nq.enqueueUrgentNotification(new ShutdownNotification);
		// Poco::Thread::join() is safe to call on a never-started or
		// already-joined thread.
		_enqueueThread.join();
		_queueStopped.store(true, std::memory_order_relaxed);
		_nq.clear();
	}

	for (Thread& worker: _workers)
	{
		worker.join();
	}

	// Released after the unlock.
	ObserversMap lists;
	std::deque<AbstractObserverPtr> ready;
	{
		std::lock_guard<std::mutex> lock(_listsMutex);
		lists.swap(_lists);
		ready.swap(_ready);
	}
}


void AsyncNotificationCenter::observerRemoved(const AbstractObserverPtr& pObserver)
{
	if (_mode == AsyncMode::NOTIFY || _mode == AsyncMode::BOTH)
	{
		// Released after the unlock.
		ObserversMap::node_type node;
		std::lock_guard<std::mutex> lock(_listsMutex);
		node = _lists.extract(pObserver);
		if (node.empty()) return;
		const ObserverQueue& queue = node.mapped();
		// With a batch, a worker calls the observer: it is not in _ready.
		if (queue.pBatch != nullptr)
			queue.pBatch->observerRemoved.store(true, std::memory_order_relaxed);
		else if (queue.scheduled)
			std::erase(_ready, pObserver);
	}
}


void AsyncNotificationCenter::dequeue()
{
	std::deque<Notification::Ptr> batch;
	while (true)
	{
		// Released before the thread waits.
		Notification::Ptr pNf;
		if (batch.empty())
		{
			pNf = _nq.waitDequeueNotification();
			if (pNf.cast<ShutdownNotification>() != nullptr) break;
			// One lock per batch, so that posting threads do not wait for this one.
			// dequeueAll() allocates: not called for an empty queue.
			if (const int queued = _nq.size(); queued > 0)
			{
				// First, so that backlog() does not miss them.
				_batchRemaining.store(static_cast<std::size_t>(queued), std::memory_order_relaxed);
				batch = _nq.dequeueAll();
			}
		}
		else
		{
			// Before the next one is taken: stop() discards only what backlog() counts.
			if (_stopping.load(std::memory_order_relaxed)) break;
			pNf = std::move(batch.front());
			batch.pop_front();
		}
		_batchRemaining.store(batch.size(), std::memory_order_relaxed);
		try
		{
			notifyObservers(pNf);
		}
		catch (...)
		{
			Poco::ErrorHandler::handle(std::current_exception());
		}
	}
	_batchRemaining.store(0, std::memory_order_relaxed);
}


void AsyncNotificationCenter::reschedule(const AbstractObserverPtr& pObserver, ObserverQueue& queue)
{
	if (queue.pending.empty()) queue.scheduled = false;
	else _ready.push_back(pObserver);
}


std::size_t AsyncNotificationCenter::pendingCount(const ObserverQueue& queue)
{
	const std::size_t remaining = queue.pBatch != nullptr ? queue.pBatch->remaining.load(std::memory_order_relaxed) : 0;
	return queue.pending.size() + remaining;
}


Notification::Ptr AsyncNotificationCenter::takeBatch(Batch& batch, std::unique_lock<std::mutex>& lock)
{
	_readyCondition.wait(lock, [this] { return _stopping || !_ready.empty(); });
	if (_stopping) return nullptr;

	batch.pObserver = std::move(_ready.front());
	_ready.pop_front();
	auto it = _lists.find(batch.pObserver);
	poco_assert_dbg (it != _lists.end());
	ObserverQueue& queue = it->second;
	Notification::Ptr pNotification = std::move(queue.pending.front());
	queue.pending.pop_front();
	++queue.running;
	if (_dispatch == DispatchMode::SERIAL)
	{
		batch.notifications.swap(queue.pending);
		batch.remaining.store(batch.notifications.size(), std::memory_order_relaxed);
		batch.observerRemoved.store(false, std::memory_order_relaxed);
		queue.pBatch = &batch;
	}
	else
	{
		// Another worker can take the observer during the call.
		reschedule(batch.pObserver, queue);
	}
	return pNotification;
}


void AsyncNotificationCenter::callObserver(Batch& batch, Notification::Ptr pNotification) noexcept
{
	const bool single = batch.notifications.empty();
	std::chrono::steady_clock::time_point startTime;
	if (!single) startTime = std::chrono::steady_clock::now();
	notifyObserver(*batch.pObserver, pNotification);
	if (single || std::chrono::steady_clock::now() - startTime > MAX_BATCHED_CALL_TIME) return;
	for (std::size_t calls {1}; calls < MAX_BATCH_SIZE && !batch.notifications.empty(); ++calls)
	{
		pNotification.reset(); // Its destructor can remove the observer.
		// Before the next one is taken: stop() discards only what backlog() counts.
		if (_stopping.load(std::memory_order_relaxed) || batch.observerRemoved.load(std::memory_order_relaxed)) break;
		pNotification = std::move(batch.notifications.front());
		batch.notifications.pop_front();
		batch.remaining.store(batch.notifications.size(), std::memory_order_relaxed);
		notifyObserver(*batch.pObserver, pNotification);
	}
}


void AsyncNotificationCenter::returnBatch(Batch& batch, std::unique_lock<std::mutex>& lock)
{
	auto it = _lists.find(batch.pObserver);
	if (it == _lists.end())
	{
		// The observer was removed. These can be the last references.
		lock.unlock();
		batch.pObserver.reset();
		batch.notifications.clear();
		lock.lock();
		return;
	}
	ObserverQueue& queue = it->second;
	--queue.running;
	if (_dispatch == DispatchMode::SERIAL)
	{
		queue.pending.splice(queue.pending.begin(), batch.notifications);
		queue.pBatch = nullptr;
		reschedule(batch.pObserver, queue);
	}
	batch.pObserver.reset(); // _lists holds the observer: no destructor runs here
}


void AsyncNotificationCenter::dispatchNotifications()
{
	Batch batch;
	std::unique_lock<std::mutex> lock(_listsMutex);
	while (true)
	{
		Notification::Ptr pNotification = takeBatch(batch, lock);
		if (pNotification == nullptr) break;
		const bool anyReady = !_ready.empty();
		lock.unlock();
		if (anyReady) _readyCondition.notify_one();
		// Releases the notification before the lock is taken: its destructor can use the center.
		callObserver(batch, std::move(pNotification));
		lock.lock();
		returnBatch(batch, lock);
	}
}


} // namespace Poco
