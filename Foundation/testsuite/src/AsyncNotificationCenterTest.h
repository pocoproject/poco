//
// AsyncNotificationCenterTest.h
//
// Definition of the AsyncNotificationCenterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AsyncNotificationCenterTest_INCLUDED
#define AsyncNotificationCenterTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include "Poco/Notification.h"
#include "Poco/AutoPtr.h"
#include "Poco/Mutex.h"
#include "Poco/AsyncNotificationCenter.h"
#include <set>


class TestNotification;


class AsyncNotificationCenterTest: public CppUnit::TestCase
{
public:
	explicit AsyncNotificationCenterTest(const std::string& name);
	~AsyncNotificationCenterTest() override;

	void testAsyncObserver();
		/// Tests AsyncObserver with NotificationCenter (async dispatch in observer's own thread)

	void testAsyncNotificationCenter();
		/// Tests AsyncObserver with AsyncNotificationCenter (async dispatch in NC's worker pool)

	void testAsyncNotificationCenterModes();
		/// Tests AsyncNotificationCenter modes: ENQUEUE, NOTIFY, and BOTH

	void testAsyncNotificationCenterWorkerCount();
		/// Tests AsyncNotificationCenter with custom worker thread count

	void testAsyncNotificationCenterDefaultWorkers();
		/// Tests that default worker count scales with CPU cores (2-6 workers)

	void testNoWorkers();
		/// Tests that NOTIFY and BOTH mode refuse 0 workers and that ENQUEUE mode needs none

	void testAsyncNotificationCenterBacklog();
		/// Tests backlog() method returns queued notification count

	void testAsyncNotificationCenterParallelDispatch();
		/// Tests that multiple workers dispatch notifications in parallel

	void testMixedNObserversAndAsyncObservers();
		/// Tests mixing NObserver and AsyncObserver in same NotificationCenter

	void testSynchronousDispatch();
		/// Tests synchronousDispatch() method that returns results from sync observers

	void testErrorHandling();
		/// Tests that exceptions thrown by observers are handled gracefully

	void testThreadSafety();
		/// Tests concurrent postNotification() calls from multiple threads

	void testObserverLifecycle();
		/// Tests removing observers while notifications are being dispatched

	void testCleanupDestruction();
		/// Tests stopping AsyncNotificationCenter while notifications are queued/processing

	void testStopWakesIdleWorkers();
		/// Tests that stop() and destruction wake idle workers promptly

	void testRemoveDuringDispatch();
		/// Tests that removing an observer during dispatch does not delay other pending notifications

	void testRemovedObserverReleased();
		/// Tests that removing an observer with no pending notifications releases its clone

	void testRemoveReleasesNotificationsOutsideLock();
		/// Tests that the notifications of a removed observer are released outside the lock of the center

	void testRemoveAndReaddCycles();
		/// Tests that repeated observer removal and re-addition releases every clone

	void testEdgeCases();
		/// Tests edge cases: empty observer list, stress testing, dynamic observer registration

	void testFreeWorkerServesAnotherObserver();
		/// Tests that a worker serves another observer while one observer blocks a worker

	void testNoLostWakeUp();
		/// Tests that a notification for two observers wakes a second worker

	void testObserversServedInTurn();
		/// Tests that one worker serves the observers with pending notifications in turn

	void testSlowObserverYieldsWorker();
		/// Tests that a slow observer gives the worker to another one before its batch ends

	void testNotificationsInOrderPerObserver();
		/// Tests that serial dispatch calls an observer in posting order, from one worker at a time

	void testParallelDispatchCallsObserverConcurrently();
		/// Tests that parallel dispatch calls one observer from several workers at the same time

	void testHandlerExceptionsReachErrorHandler();
		/// Tests that exceptions from handlers called by a worker go to the ErrorHandler

	void testHandlerExceptionEnqueueNotifiesOtherObservers();
		/// Tests that in ENQUEUE mode the observers after a throwing one get the notification

	void testNotificationReleasedBeforeWait();
		/// Tests that a delivered notification is released before the thread waits for the next one

	void testBacklogDrained();
		/// Tests that stop() discards nothing after backlog() has returned 0

	void testBacklogCountsAsyncObserverQueue();
		/// Tests that backlog() counts the queue of an AsyncObserver

	void testObserversRemovedBeforeMembers();
		/// Tests that the destructor removes the observers before the members are destroyed

	void testObserverRemovedWhileHandled();
		/// Tests that an observer removed during its handler gets no further call and is released

	void testWorkersArePocoThreads();
		/// Tests that the workers are Poco::Thread objects with their own ThreadLocal storage

	void testPostAfterStopIgnored();
		/// Tests that a notification posted after stop() is ignored

	void testStopDiscardsQueue();
		/// Tests that stop() discards the notifications in the queue

	void testStopDiscardsBatch();
		/// Tests that stop() discards the notifications that the queue thread has taken

	void testStopReleasesNotificationsOutsideLock();
		/// Tests that stop() releases the pending notifications outside the lock of the center

	void testHandlerRemovesOwnObserver();
		/// Tests that a handler can remove its own observer

	void testHandlerPostsToOwnCenter();
		/// Tests that a handler can post to its own center and is not called twice at the same time

	void testObserverName();
		/// Tests that copies and assignments of an observer keep its name and that equals() ignores it

	void testSlowHandlerEvent();
		/// Tests that a handler call above the slow handler threshold fires slowHandler

	void testObserverStatus();
		/// Tests that observerStatus() reports the pending and running notifications of each observer

	void testLongBacklogLetsOtherObserversTurn();
		/// Tests that an observer with many pending notifications does not hold the worker until all are handled

	void testBacklogCountsTakenNotifications();
		/// Tests that backlog() and observerStatus() count the notifications that a worker has taken

	void testNotificationReleasedAfterItsCall();
		/// Tests that a worker releases each notification after its call, not with the last one it has taken

	void testObserverRemovedDuringBatch();
		/// Tests that a removed observer gets no further call for the notifications that its worker has taken

	void testBatchReleasesNotificationsOutsideLock();
		/// Tests that the rest of a batch of a removed observer is released outside the lock of the center

	void testObserverRemovedByNotificationDestructor();
		/// Tests that an observer which the destructor of a notification removes gets no further call

	void testStopDiscardsTakenNotifications();
		/// Tests that stop() discards the notifications that a worker has taken

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

protected:
	void handleNObs(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handleAsync1(const Poco::AutoPtr<TestNotification>& pNf);
	void handleAsync2(const Poco::AutoPtr<TestNotification>& pNf);
	void handleAuto(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handleCount(const Poco::AutoPtr<Poco::Notification>& pNf);
	Poco::NotificationResult handleSync(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handleThrow(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handleThreadSafe(const Poco::AutoPtr<Poco::Notification>& pNf);
	bool matchAsync(const std::string& name) const;

	void resetState();
		/// Resets test state between sub-tests. Not to be confused with setUp() which is called by the framework.

	void workerCount(Poco::AsyncNotificationCenter::AsyncMode mode);
	void backlog(Poco::AsyncNotificationCenter::AsyncMode mode);
	void parallelDispatch(Poco::AsyncNotificationCenter::AsyncMode mode);
	void parallelDispatchCallsObserverConcurrently(Poco::AsyncNotificationCenter::AsyncMode mode);
	void mixedNObserversAndAsyncObservers(Poco::AsyncNotificationCenter::AsyncMode mode);
	void synchronousDispatch(Poco::AsyncNotificationCenter::AsyncMode mode);
	void notificationsInOrderPerObserver(Poco::AsyncNotificationCenter::AsyncMode mode);
	void notificationReleasedBeforeWait(Poco::AsyncNotificationCenter::AsyncMode mode);
	void postAfterStopIgnored(Poco::AsyncNotificationCenter::AsyncMode mode);
	void handlerRemovesOwnObserver(Poco::AsyncNotificationCenter::AsyncMode mode);
	void handlerPostsToOwnCenter(Poco::AsyncNotificationCenter::AsyncMode mode);
	void slowHandlerEvent(Poco::AsyncNotificationCenter::AsyncMode mode);

private:
	std::set<std::string> _set;
	std::atomic<bool> _handleNObsDone = false;
	std::atomic<bool> _handleAuto1Done = false;
	std::atomic<bool> _handleAsync1Done = false;
	std::atomic<bool> _handleAsync2Done = false;
	std::atomic<int> _notificationCount = 0;
	std::atomic<int> _syncCallCount = 0;
	std::atomic<int> _threadSafeCount = 0;
	std::atomic<int> _exceptionCount = 0;
	Poco::Mutex _mutex;
};


#endif // AsyncNotificationCenterTest_INCLUDED
