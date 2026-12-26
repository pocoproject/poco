//
// AsyncNotificationCenter.h
//
// Library: Foundation
// Package: Notifications
// Module:  AsyncNotificationCenter
//
// Definition of the AsyncNotificationCenter class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_AsyncNotificationCenter_INCLUDED
#define Foundation_AsyncNotificationCenter_INCLUDED

#include "Poco/Foundation.h"
#include "Poco/NotificationCenter.h"
#include "Poco/Thread.h"
#include "Poco/NotificationQueue.h"
#include "Poco/AsyncObserver.h"
#include "Poco/BasicEvent.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <optional>
#include <string>
#include <vector>
#include <list>
#include <map>

namespace Poco {


class Foundation_API AsyncNotificationCenter: public NotificationCenter
	/// AsyncNotificationCenter decouples posting of notifications
	/// from notifying subscribers by calling observers' notification
	/// handler in a dedicated thread.
	///
	/// It supports multiple modes of operation:
	///
	/// - ENQUEUE: Notifications are added to a queue, separate single thread
	///            asynchronously dispatches them to observers sequentially
	///
	/// - NOTIFY: Notifications are added to a list for each observer, multiple
	///           worker threads process notifications in parallel
	///
	/// - BOTH: Combination of both modes, notifications are enqueued and worker
	///         threads dispatch them to observers in parallel.
	///
	/// An exception from a handler that a thread of the center calls is passed
	/// to Poco::ErrorHandler.
	///
	/// NOTIFY and BOTH mode:
	///
	/// With serial dispatch (the default), each registered observer gets its
	/// notifications in the order of posting, from one worker at a time. With
	/// parallel dispatch, several workers call an observer at the same time, in
	/// no defined order: its handler must be thread-safe, and one slow observer
	/// can hold every worker.
	///
	/// With serial dispatch, a worker calls an observer for a limited number of
	/// its pending notifications, then serves the next observer.
	///
	/// A handler that does not return holds its worker; when every worker is
	/// held, the other observers wait. The number of pending notifications is
	/// not limited.
	///
	/// A matcher must not call the center or wait for a lock that another
	/// thread holds while it calls the center.
	///
	/// Note about using AsyncObserver
	///
	/// Although it is possible to use them with AsyncNotificationCenter,
	/// it is more efficient to use NObserver.
{
public:

	enum class AsyncMode { ENQUEUE,	NOTIFY, BOTH };
		/// ENQUEUE: Notifications are enqueued in a separate thread.
		/// NOTIFY: Notifications are dispatched to observers from worker threads
		/// BOTH: Notifications are enqueued and dispatched to observers in worker threads.

	enum class DispatchMode
		/// How the workers call an observer in NOTIFY and BOTH mode.
	{
		SERIAL,
			/// One worker at a time, in the order of posting.
		PARALLEL
			/// Several workers at the same time, in no defined order.
	};

	struct HandlerEvent
		/// A handler call that took longer than the slow handler threshold.
	{
		std::string observerName;
		Notification::Ptr pNotification;
		std::chrono::steady_clock::duration elapsed {};
		bool failed {false};
			/// True if the handler threw an exception.
	};

	struct ObserverStatus
		/// The state of one observer in NOTIFY and BOTH mode.
	{
		std::string name;
		std::size_t pending {0};
			/// Notifications that wait for a worker.
		std::size_t running {0};
			/// Workers that call the observer.
	};

	BasicEvent<const HandlerEvent> slowHandler;
		/// Fired after a handler took longer than the slow handler threshold, in the
		/// thread that called it. For an AsyncObserver, only the hand-over to its
		/// own thread is measured. A handler that does not return is not reported;
		/// observerStatus() shows it as running, except in ENQUEUE mode.

	explicit AsyncNotificationCenter(AsyncMode mode = AsyncMode::ENQUEUE);
		/// Creates the AsyncNotificationCenter with default worker count and starts the notifying thread and workers.

	AsyncNotificationCenter(AsyncMode mode, std::size_t workersCount, DispatchMode dispatch = DispatchMode::SERIAL);
		/// Creates the AsyncNotificationCenter with explicit worker count and starts the notifying thread and workers.
		/// Both values have no effect in ENQUEUE mode. workersCount must be greater than 0 in NOTIFY and BOTH mode.

	~AsyncNotificationCenter() override;
		/// Calls stop(), removes the observers and destroys the AsyncNotificationCenter.

	AsyncNotificationCenter& operator = (const AsyncNotificationCenter&) = delete;
	AsyncNotificationCenter(const AsyncNotificationCenter&) = delete;
	AsyncNotificationCenter& operator = (AsyncNotificationCenter&&) = delete;
	AsyncNotificationCenter(AsyncNotificationCenter&&) = delete;

	void postNotification(Notification::Ptr pNotification) override;
		/// Enqueues notification into the notification queue.
		/// Does nothing after stop().

	[[nodiscard]] int backlog() const override;
		/// Returns the number of notifications that wait for delivery, in the
		/// notification queue, for a worker or in the own queue of an observer.
		/// A notification counts once until it is passed to the observers, then once
		/// for each observer it waits for. The value is approximate while notifications
		/// are posted or passed on, and does not count a notification that a thread of
		/// the center is delivering or passing on.

	void setSlowHandlerThreshold(std::optional<std::chrono::steady_clock::duration> threshold);
		/// Sets the time above which a handler call fires slowHandler. Without a value
		/// (the default) calls are not measured. Must not be negative.

	[[nodiscard]] std::optional<std::chrono::steady_clock::duration> getSlowHandlerThreshold() const;
		/// Returns the slow handler threshold.

	[[nodiscard]] std::vector<ObserverStatus> observerStatus() const;
		/// Returns the status of every observer that has been passed a notification.
		/// Empty in ENQUEUE mode and after stop().

	[[nodiscard]] std::vector<NotificationResult> synchronousDispatch(Notification::Ptr pNotification);
		/// Dispatches the notification synchronously to all observers that have a function
		/// for synchronous notification processing and accept the notification.
		/// This method blocks until the notification is processed by
		/// all observers. Returns results from all observers that accepted the notification.

	template <class C, class N>
	void addAsyncObserver(C& object, void (C::*method)(const AutoPtr<N>&), bool (C::*matcher)(const std::string&) const = nullptr)
		/// Convenience method for registering an AsyncObserver.
		/// Creates an AsyncObserver<C, N> with optional matcher and registers it.
		/// Usage:
		///     asyncNotificationCenter.addAsyncObserver(*this, &MyClass::handleNotification);
		///     asyncNotificationCenter.addAsyncObserver(*this, &MyClass::handleNotification, &MyClass::matchNotification);
	{
		addObserver(AsyncObserver<C, N>(object, method, matcher));
	}

	template <class C, class N>
	void removeAsyncObserver(C& object, void (C::*method)(const AutoPtr<N>&), bool (C::*matcher)(const std::string&) const = nullptr)
		/// Convenience method for unregistering an AsyncObserver.
		/// Removes the AsyncObserver<C, N> with the given callback and matcher.
	{
		removeObserver(AsyncObserver<C, N>(object, method, matcher));
	}

	[[nodiscard]] static std::size_t defaultWorkersCount();
		/// Returns the default number of worker threads based on hardware capabilities.
		/// Scales from 2 (embedded) to 6 (server) based on available CPU cores.

	void stop();
		/// Stops async dispatch: waits for running handlers, joins the threads and
		/// discards pending notifications. Idempotent - the destructor also calls it.
		/// Lets a consumer quiesce async dispatch before destroying objects the
		/// observers depend on (e.g. a DB session pool). Does not end the thread of an
		/// AsyncObserver, which handles its own queue until the observer is removed.
		/// Must not be called from a handler or by several threads at the same time.

protected:

	void notifyObservers(Notification::Ptr& pNotification) override;
	void observerRemoved(const AbstractObserverPtr& pObserver) override;

private:
	void start();
	void dequeue();

	void notifyObserver(const AbstractObserver& observer, Notification::Ptr& pNotification);
		/// Calls the handler, reports its exception and fires slowHandler.


	class ShutdownNotification: public Notification
		/// Internal notification used to signal the dequeue loop to stop.
	{
	};

	static constexpr std::chrono::steady_clock::duration NO_THRESHOLD {-1};

	static constexpr std::size_t MAX_BATCH_SIZE {8};
		/// Calls of an observer before its worker serves the next one.

	static constexpr std::chrono::milliseconds MAX_BATCHED_CALL_TIME {1};
		/// After a first call that takes longer, the worker serves the next observer.

	const AsyncMode _mode { AsyncMode::ENQUEUE };

	std::atomic<std::chrono::steady_clock::duration> _slowHandlerThreshold {NO_THRESHOLD};

	// Async enqueue for notifications
	Thread _enqueueThread;
	NotificationQueue _nq;
	std::atomic<bool> _queueStopped {false};
		/// Set after the queue thread ended; tested before and after a post enqueues.

	// Async notification dispatching

	using NotificationList = std::list<Notification::Ptr>;

	struct Batch
		/// The observer that a worker calls, and the notifications for its next calls.
	{
		AbstractObserverPtr pObserver;
		NotificationList notifications;
		std::atomic<std::size_t> remaining {0};
			/// The size of notifications, for other threads.
		std::atomic<bool> observerRemoved {false};
			/// The observer gets no further notification.
	};

	struct ObserverQueue
	{
		NotificationList pending;
		bool scheduled {false};
			/// In _ready or, with serial dispatch, called by a worker.
		std::size_t running {0};
		Batch* pBatch {nullptr};
			/// With serial dispatch, the batch of the worker that calls the observer:
			/// set by takeBatch(), cleared by returnBatch().
	};

	using ObserversMap = std::map<AbstractObserverPtr, ObserverQueue>;

	void reschedule(const AbstractObserverPtr& pObserver, ObserverQueue& queue);
		/// Puts the observer at the end of _ready, or marks it as not scheduled if
		/// nothing is pending. _listsMutex must be held.

	[[nodiscard]] static std::size_t pendingCount(const ObserverQueue& queue);
		/// Returns the number of notifications of the observer that wait for a
		/// worker. _listsMutex must be held.

	[[nodiscard]] Notification::Ptr takeBatch(Batch& batch, std::unique_lock<std::mutex>& lock);
		/// Waits for an observer, puts it into the batch and returns its next notification.
		/// With serial dispatch, the batch gets the other pending notifications as well.
		/// Returns null when the center stops. _listsMutex must be held.

	void callObserver(Batch& batch, Notification::Ptr pNotification) noexcept;
		/// Calls the observer with the notification and those of the batch, up to
		/// MAX_BATCH_SIZE, until the center stops or the observer is removed. A slow
		/// first call ends the batch.
		/// _listsMutex must not be held.

	void returnBatch(Batch& batch, std::unique_lock<std::mutex>& lock);
		/// Gives the observer back with the notifications left. If the observer was
		/// removed, releases them instead, with _listsMutex unlocked meanwhile.
		/// The batch is empty then, and nothing refers to it. _listsMutex must be held.

	void dispatchNotifications();
		/// Dispatching function executed by each worker thread.

	const std::size_t _workersCount;
		/// Number of worker threads to process notifications.

	const DispatchMode _dispatch;

	std::deque<Thread> _workers;

	ObserversMap _lists;
		/// The entry of an observer is erased in observerRemoved().

	std::deque<AbstractObserverPtr> _ready;
		/// Observers that a worker can take, in the order they became ready.

	std::atomic<bool> _stopping {false};

	mutable std::mutex _listsMutex;
		/// Protects _lists, _ready and writes of _stopping.

	std::condition_variable _readyCondition;

	std::atomic<std::size_t> _batchRemaining {0};
		/// Taken from _nq and not yet dispatched. Apart from the members that a post
		/// reads, because it is written for every notification.
};
} // namespace Poco


#endif // Foundation_AsyncNotificationCenter_INCLUDED
