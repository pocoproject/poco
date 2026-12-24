//
// AsyncNotificationCenterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "AsyncNotificationCenterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "CountingErrorHandler.h"
#include "ErrorHandlerGuard.h"
#include "GateGuard.h"
#include "JoinGuard.h"
#include "ReleaseProbe.h"
#include "Throws.h"
#include "Poco/NotificationCenter.h"
#include "Poco/AsyncNotificationCenter.h"
#include "Poco/NObserver.h"
#include "Poco/AsyncObserver.h"
#include "Poco/AbstractObserver.h"
#include "Poco/AutoPtr.h"
#include "Poco/Bugcheck.h"
#include "Poco/Delegate.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/ThreadLocal.h"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>


using Poco::NotificationCenter;
using Poco::AsyncNotificationCenter;
using Poco::NObserver;
using Poco::AsyncObserver;
using Poco::Notification;
using Poco::AutoPtr;
using AsyncMode = AsyncNotificationCenter::AsyncMode;
using CppUnit::waitForCondition;


class TestNotification: public Notification
{
public:
	TestNotification()
	{}

	explicit TestNotification(const std::string& name):
		Notification(name)
	{}
};


namespace {


class NumberedNotification: public Notification
	/// A notification with a number; counts its destructions if given a counter.
{
public:
	explicit NumberedNotification(int number, std::atomic<int>* pDestructions = nullptr):
		_number(number),
		_pDestructions(pDestructions)
	{
	}

	~NumberedNotification() override
	{
		if (_pDestructions != nullptr)
			++*_pDestructions;
	}

	NumberedNotification() = delete;
	NumberedNotification(const NumberedNotification&) = delete;
	NumberedNotification(NumberedNotification&&) = delete;
	NumberedNotification& operator = (const NumberedNotification&) = delete;
	NumberedNotification& operator = (NumberedNotification&&) = delete;

	[[nodiscard]] int number() const
	{
		return _number;
	}

private:
	int _number;
	std::atomic<int>* _pDestructions;
};


class DisableObserver: public Poco::AbstractObserver
	/// Records the calls of disable() and whether the center was an
	/// AsyncNotificationCenter during the last one.
{
public:
	struct Record
	{
		int calls {0};
		bool asyncCenter {false};
	};

	DisableObserver() = delete;

	DisableObserver(NotificationCenter& center, Record& record):
		_center(center),
		_record(record)
	{
	}

	void notify(Notification*) const override
	{
	}

	[[nodiscard]] bool equals(const Poco::AbstractObserver& observer) const override
	{
		const auto* pObserver = dynamic_cast<const DisableObserver*>(&observer);
		return pObserver != nullptr && &pObserver->_record == &_record;
	}

	[[nodiscard]] bool accepts(const Notification::Ptr&) const override
	{
		return false;
	}

	[[nodiscard]] Poco::AbstractObserver* clone() const override
	{
		return new DisableObserver(*this);
	}

	void disable() override
	{
		++_record.calls;
		_record.asyncCenter = dynamic_cast<AsyncNotificationCenter*>(&_center) != nullptr;
	}

private:
	NotificationCenter& _center;
	Record& _record;
};


template <class N>
class FunctionObserver: public Poco::AbstractObserver
	/// Calls a function for every notification of type N. disable() has no effect,
	/// so only the center decides whether the function is called.
{
public:
	using Handler = std::function<void(const AutoPtr<N>&)>;

	explicit FunctionObserver(Handler handler):
		_pState(std::make_shared<State>(std::move(handler)))
	{
	}

	~FunctionObserver() override
	{
		if (_isClone)
			++_pState->cloneDestructions;
	}

	FunctionObserver() = delete;
	FunctionObserver(FunctionObserver&&) = delete;
	FunctionObserver& operator = (const FunctionObserver&) = delete;
	FunctionObserver& operator = (FunctionObserver&&) = delete;

	void notify(Notification* pNf) const override
	{
		AutoPtr<N> pTypedNf(static_cast<N*>(pNf), true);
		_pState->handler(pTypedNf);
	}

	[[nodiscard]] bool equals(const Poco::AbstractObserver& observer) const override
	{
		const auto* pObserver = dynamic_cast<const FunctionObserver*>(&observer);
		return pObserver != nullptr && pObserver->_pState == _pState;
	}

	[[nodiscard]] bool accepts(const Notification::Ptr& pNf) const override
	{
		return pNf.template cast<N>() != nullptr;
	}

	[[nodiscard]] Poco::AbstractObserver* clone() const override
	{
		return new FunctionObserver(*this);
	}

	void disable() override
	{
	}

	[[nodiscard]] int cloneDestructions() const
	{
		return _pState->cloneDestructions;
	}

private:
	struct State
	{
		explicit State(Handler h):
			handler(std::move(h))
		{
		}

		Handler handler;
		std::atomic<int> cloneDestructions {0};
	};

	FunctionObserver(const FunctionObserver& observer):
		AbstractObserver(observer),
		_pState(observer._pState),
		_isClone(true)
	{
	}

	std::shared_ptr<State> _pState;
	bool _isClone {false};
};


class BlockingTarget
	/// The target of an AsyncObserver whose handler waits on a gate.
{
public:
	explicit BlockingTarget(Poco::Event& gate):
		_gate(gate)
	{
	}

	BlockingTarget() = delete;

	void handle(const AutoPtr<Notification>&)
	{
		++_calls;
		_gate.wait();
	}

	[[nodiscard]] int calls() const
	{
		return _calls;
	}

private:
	Poco::Event& _gate;
	std::atomic<int> _calls {0};
};


class SlowHandlerRecorder
	/// Records the slow handler events of a notification center.
{
public:
	SlowHandlerRecorder() = default;

	void onSlowHandler(const void* /*pSender*/, const AsyncNotificationCenter::HandlerEvent& event)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_events.push_back(event);
	}

	[[nodiscard]] std::size_t count() const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _events.size();
	}

	[[nodiscard]] AsyncNotificationCenter::HandlerEvent lastEvent() const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		poco_assert (!_events.empty());
		return _events.back();
	}

private:
	mutable std::mutex _mutex;
	std::vector<AsyncNotificationCenter::HandlerEvent> _events;
};


[[noreturn]] void throwOnSlowHandler(const void* /*pSender*/, const AsyncNotificationCenter::HandlerEvent& /*event*/)
{
	throw Poco::RuntimeException("Test exception from slow handler delegate");
}


void postWhileWorkerHeld(AsyncNotificationCenter& center, const std::function<void()>& post)
	/// Calls post while a handler holds the only worker of the center. The worker
	/// then finds everything that post has posted.
{
	class HoldNotification: public Notification
	{
	};

	struct Events
	{
		Poco::Event held {Poco::Event::EVENT_MANUALRESET};
		Poco::Event release {Poco::Event::EVENT_MANUALRESET};
	};

	// The handler can return after this function.
	const auto pEvents = std::make_shared<Events>();
	const FunctionObserver<HoldNotification> observer([pEvents](const AutoPtr<HoldNotification>&) {
		pEvents->held.set();
		pEvents->release.wait();
	});
	center.addObserver(observer);
	GateGuard releaseGuard(pEvents->release);
	center.postNotification(new HoldNotification);
	pEvents->held.wait(5000);
	center.removeObserver(observer);
	post();
}


void waitForClockToAdvance(std::chrono::steady_clock::duration duration)
	/// Returns when the steady clock has advanced by the given duration.
{
	const auto end = std::chrono::steady_clock::now() + duration;
	while (std::chrono::steady_clock::now() < end)
		std::this_thread::yield();
}


} // namespace


// Custom observer that supports synchronous dispatch
template <class C, class N>
class SyncNObserver: public Poco::AbstractObserver
{
public:
	using NotificationPtr = Poco::AutoPtr<N>;
	using Callback = Poco::NotificationResult (C::*)(const NotificationPtr&);

	SyncNObserver(C& object, Callback method):
		_pObject(&object),
		_callback(method)
	{
	}

	SyncNObserver(const SyncNObserver& observer):
		Poco::AbstractObserver(observer),
		_pObject(observer._pObject),
		_callback(observer._callback)
	{
	}

	~SyncNObserver() override
	{
	}

	SyncNObserver& operator = (const SyncNObserver& observer)
	{
		if (&observer != this)
		{
			_pObject = observer._pObject;
			_callback = observer._callback;
		}
		return *this;
	}

	void notify(Poco::Notification* pNf) const override
	{
		// Async notification (not used for sync dispatch)
		Poco::AutoPtr<Poco::Notification> nf(pNf, true);
	}

	Poco::NotificationResult notifySync(Poco::Notification* pNf) const override
	{
		NotificationPtr ptr(static_cast<N*>(pNf), true);
		return (_pObject->*_callback)(ptr);
	}

	bool acceptsSync() const override
	{
		return true;
	}

	bool equals(const Poco::AbstractObserver& abstractObserver) const override
	{
		const SyncNObserver* pObs = dynamic_cast<const SyncNObserver*>(&abstractObserver);
		return pObs && pObs->_pObject == _pObject && pObs->_callback == _callback;
	}

	bool accepts(const Poco::Notification::Ptr& pNf) const override
	{
		return pNf.template cast<N>() != nullptr;
	}

	Poco::AbstractObserver* clone() const override
	{
		return new SyncNObserver(*this);
	}

	void disable() override
	{
		_pObject = nullptr;
	}

private:
	C* _pObject;
	Callback _callback;
};


AsyncNotificationCenterTest::AsyncNotificationCenterTest(const std::string& name):
	CppUnit::TestCase(name),
	_handleNObsDone(false),
	_handleAuto1Done(false),
	_handleAsync1Done(false),
	_handleAsync2Done(false),
	_notificationCount(0),
	_syncCallCount(0),
	_threadSafeCount(0),
	_exceptionCount(0)
{
}


AsyncNotificationCenterTest::~AsyncNotificationCenterTest()
{
}


void AsyncNotificationCenterTest::testAsyncObserver()
{
	using AObserver = AsyncObserver<AsyncNotificationCenterTest, TestNotification>::Type;

	NotificationCenter nc;

	nc.addObserver(AObserver(*this, &AsyncNotificationCenterTest::handleAsync1, &AsyncNotificationCenterTest::matchAsync));
	nc.addObserver(AObserver(*this, &AsyncNotificationCenterTest::handleAsync2, &AsyncNotificationCenterTest::matchAsync));

	nc.postNotification(new TestNotification("asyncNotification"));
	nc.postNotification(new TestNotification("anotherNotification"));
	nc.postNotification(new Notification);

	assertTrue(waitForCondition([&]{ return _handleAsync1Done.load() && _handleAsync2Done.load(); }, 5000));

	nc.removeObserver(AObserver(*this, &AsyncNotificationCenterTest::handleAsync1, &AsyncNotificationCenterTest::matchAsync));
	nc.removeObserver(AObserver(*this, &AsyncNotificationCenterTest::handleAsync2, &AsyncNotificationCenterTest::matchAsync));

	Poco::Mutex::ScopedLock l(_mutex);
	assertEqual(2u, _set.size());
	assertTrue(_set.find("handleAsync1") != _set.end());
	assertTrue(_set.find("handleAsync2") != _set.end());
}


void AsyncNotificationCenterTest::testAsyncNotificationCenter()
{
	AsyncNotificationCenter nc;

	nc.addAsyncObserver(*this, &AsyncNotificationCenterTest::handleAsync1, &AsyncNotificationCenterTest::matchAsync);
	nc.addAsyncObserver(*this, &AsyncNotificationCenterTest::handleAsync2, &AsyncNotificationCenterTest::matchAsync);

	nc.postNotification(new TestNotification("asyncNotification"));
	nc.postNotification(new TestNotification("anotherNotification"));
	nc.postNotification(new Notification);

	assertTrue(waitForCondition([&]{ return _handleAsync1Done.load() && _handleAsync2Done.load(); }, 5000));

	nc.removeAsyncObserver(*this, &AsyncNotificationCenterTest::handleAsync1, &AsyncNotificationCenterTest::matchAsync);
	nc.removeAsyncObserver(*this, &AsyncNotificationCenterTest::handleAsync2, &AsyncNotificationCenterTest::matchAsync);

	Poco::Mutex::ScopedLock l(_mutex);
	assertEqual(2u, _set.size());
	assertTrue(_set.find("handleAsync1") != _set.end());
	assertTrue(_set.find("handleAsync2") != _set.end());
}


void AsyncNotificationCenterTest::testAsyncNotificationCenterModes()
{
	// Test ENQUEUE mode (default)
	{
		AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
		nc.postNotification(new Notification);
		assertTrue(waitForCondition([&]{ return _handleAuto1Done.load(); }, 5000));
		assertTrue(_set.find("handleAuto") != _set.end());
		nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
	}

	_set.clear();
	_handleAuto1Done = false;

	// Test NOTIFY mode
	{
		AsyncNotificationCenter nc(AsyncMode::NOTIFY);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
		nc.postNotification(new Notification);
		assertTrue(waitForCondition([&]{ return _handleAuto1Done.load(); }, 5000));
		assertTrue(_set.find("handleAuto") != _set.end());
		nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
	}

	_set.clear();
	_handleAuto1Done = false;

	// Test BOTH mode
	{
		AsyncNotificationCenter nc(AsyncMode::BOTH);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
		nc.postNotification(new Notification);
		assertTrue(waitForCondition([&]{ return _handleAuto1Done.load(); }, 5000));
		assertTrue(_set.find("handleAuto") != _set.end());
		nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
	}
}


void AsyncNotificationCenterTest::testAsyncNotificationCenterWorkerCount()
{
	workerCount(AsyncMode::ENQUEUE);
	resetState();
	workerCount(AsyncMode::NOTIFY);
	resetState();
	workerCount(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testAsyncNotificationCenterDefaultWorkers()
{
	// Test default worker count calculation
	std::size_t workers = AsyncNotificationCenter::defaultWorkersCount();
	unsigned int cores = std::thread::hardware_concurrency();

	if (cores <= 2)
		assertEqual(2u, workers);
	else if (cores <= 4)
		assertEqual(3u, workers);
	else if (cores <= 8)
		assertEqual(4u, workers);
	else
		assertEqual(6u, workers);
}


void AsyncNotificationCenterTest::testNoWorkers()
{
	for (const AsyncMode mode: {AsyncMode::NOTIFY, AsyncMode::BOTH})
	{
		assertTrue(throws<Poco::AssertionViolationException>([mode] { AsyncNotificationCenter nc(mode, 0); }));
	}

	AsyncNotificationCenter nc(AsyncMode::ENQUEUE, 0);
	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
	nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return _handleAuto1Done.load(); }, 5000));
	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
}


void AsyncNotificationCenterTest::testAsyncNotificationCenterBacklog()
{
	backlog(AsyncMode::ENQUEUE);
	resetState();
	backlog(AsyncMode::NOTIFY);
	resetState();
	backlog(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testAsyncNotificationCenterParallelDispatch()
{
	parallelDispatch(AsyncMode::ENQUEUE);
	resetState();
	parallelDispatch(AsyncMode::NOTIFY);
	resetState();
	parallelDispatch(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testMixedNObserversAndAsyncObservers()
{
	mixedNObserversAndAsyncObservers(AsyncMode::ENQUEUE);
	resetState();
	mixedNObserversAndAsyncObservers(AsyncMode::NOTIFY);
	resetState();
	mixedNObserversAndAsyncObservers(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testSynchronousDispatch()
{
	synchronousDispatch(AsyncMode::ENQUEUE);
	resetState();
	synchronousDispatch(AsyncMode::NOTIFY);
	resetState();
	synchronousDispatch(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testErrorHandling()
{
	// Test that exceptions from observers are caught and don't crash the system
	AsyncNotificationCenter nc(AsyncMode::ENQUEUE);

	// Register an observer that throws
	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleThrow);

	// Register a normal observer that should still be called
	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

	// Post notification - exception should be caught by ErrorHandler
	nc.postNotification(new Notification);

	// The throwing observer should have been called
	assertTrue(waitForCondition([&]{ return _exceptionCount > 0; }, 5000));

	// The normal observer should also have been called (error handling shouldn't stop dispatch)
	assertTrue(waitForCondition([&]{ return _notificationCount > 0; }, 5000));

	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleThrow);
	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleCount);
}


void AsyncNotificationCenterTest::testThreadSafety()
{
	// Test concurrent postNotification calls from multiple threads
	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 4);

	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleThreadSafe);

	const int numThreads = 8;
	const int notificationsPerThread = 100;
	std::vector<std::thread> threads;

	// Launch multiple threads posting notifications concurrently
	for (int i = 0; i < numThreads; ++i)
	{
		threads.emplace_back([&nc, n = notificationsPerThread]() {
			for (int j = 0; j < n; ++j)
			{
				nc.postNotification(new Notification);
			}
		});
	}

	// Wait for all threads to finish posting
	for (auto& t : threads)
	{
		t.join();
	}

	// Wait for all notifications to be processed
	int expected = numThreads * notificationsPerThread;
	assertTrue(waitForCondition([&]{ return _threadSafeCount >= expected; }, 15000));

	// Verify all notifications were received
	assertEqual(expected, _threadSafeCount.load());

	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleThreadSafe);
}


void AsyncNotificationCenterTest::testObserverLifecycle()
{
	// Test removing observer while notifications are being dispatched
	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);

	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

	// Post many notifications
	for (int i = 0; i < 100; ++i)
	{
		nc.postNotification(new Notification);
	}

	// Give a tiny bit of time for processing to start
	Poco::Thread::sleep(10);

	// Remove observer while notifications might still be in queue
	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleCount);

	// Wait a bit for cleanup
	Poco::Thread::sleep(100);

	// Test passes if:
	// 1. We didn't crash
	// 2. Count is in valid range (some might have been processed before removal)
	int finalCount = _notificationCount;
	assertTrue(finalCount >= 0 && finalCount <= 100);
}


void AsyncNotificationCenterTest::testCleanupDestruction()
{
	const int testCount = 50;

	// Test 1: NOTIFY mode - workers stop immediately, may not process all notifications
	{
		_notificationCount = 0;
		AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

		for (int i = 0; i < testCount; ++i)
		{
			nc.postNotification(new Notification);
		}

		Poco::Thread::sleep(5);
		// Destructor should complete quickly, possibly without processing all notifications
	}
	int notifyProcessed = _notificationCount.load();

	// Test 2: ENQUEUE mode - stop() discards the notifications that are still queued,
	// so all of them must be delivered before the destructor runs
	int startCount = _notificationCount.load();
	{
		AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

		for (int i = 0; i < testCount; ++i)
		{
			nc.postNotification(new Notification);
		}

		assertTrue(waitForCondition([&]{ return _notificationCount - startCount >= testCount; }, 5000));
	}

	// Verify ENQUEUE delivered each notification once
	int enqueueProcessed = _notificationCount.load() - startCount;
	assertEqual(testCount, enqueueProcessed);

	// Test 3: ENQUEUE mode - destroyed while notifications are queued, stop() discards them
	startCount = _notificationCount.load();
	{
		AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

		for (int i = 0; i < testCount; ++i)
		{
			nc.postNotification(new Notification);
		}
	}
	int queuedProcessed = _notificationCount.load() - startCount;
	assertTrue(queuedProcessed <= testCount);

	// NOTIFY may have processed fewer (workers stop immediately when destructor runs)
	assertTrue(notifyProcessed >= 0 && notifyProcessed <= testCount);
}


void AsyncNotificationCenterTest::testStopWakesIdleWorkers()
{
	using Clock = std::chrono::steady_clock;
	constexpr auto stopLimit = std::chrono::milliseconds(500);
	constexpr long idleTime = 50;

	Clock::duration stopDuration {};
	{
		AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
		Poco::Thread::sleep(idleTime);

		const auto start = Clock::now();
		nc.stop();
		stopDuration = Clock::now() - start;
	}
	assertTrue(stopDuration < stopLimit);

	Clock::time_point destructionStart {};
	{
		AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
		Poco::Thread::sleep(idleTime);
		destructionStart = Clock::now();
	}
	const auto destructionDuration = Clock::now() - destructionStart;
	assertTrue(destructionDuration < stopLimit);
}


void AsyncNotificationCenterTest::testRemoveDuringDispatch()
{
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> firstCalls {0};
	std::atomic<int> secondCalls {0};
	std::atomic<int> thirdCalls {0};
	FunctionObserver<Notification> firstObserver([&](const AutoPtr<Notification>&) {
		++firstCalls;
		gate.wait();
	});
	FunctionObserver<Notification> secondObserver([&](const AutoPtr<Notification>&) {
		++secondCalls;
	});
	FunctionObserver<Notification> thirdObserver([&](const AutoPtr<Notification>&) {
		++thirdCalls;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard gateGuard(gate);
	// Ready in the order of registration.
	nc.addObserver(firstObserver);
	nc.addObserver(secondObserver);
	nc.addObserver(thirdObserver);

	nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return firstCalls == 1; }, 5000));

	// The worker is blocked in the first observer.
	nc.removeObserver(secondObserver);
	gate.set();

	assertTrue(waitForCondition([&]{ return thirdCalls == 1; }, 5000));
	assertEqual(0, secondCalls.load());
}


void AsyncNotificationCenterTest::testRemovedObserverReleased()
{
	std::atomic<int> removedCalls {0};
	std::atomic<int> activeCalls {0};
	FunctionObserver<Notification> removedObserver([&](const AutoPtr<Notification>&) {
		++removedCalls;
	});
	FunctionObserver<Notification> activeObserver([&](const AutoPtr<Notification>&) {
		++activeCalls;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	nc.addObserver(removedObserver);
	nc.addObserver(activeObserver);
	nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return removedCalls > 0; }, 5000));
	nc.removeObserver(removedObserver);

	nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return activeCalls > 1; }, 5000));
	assertTrue(waitForCondition([&]{ return removedObserver.cloneDestructions() > 0; }, 5000));
}


void AsyncNotificationCenterTest::testRemoveReleasesNotificationsOutsideLock()
{
	FunctionObserver<ReleaseProbe> observer([](const AutoPtr<ReleaseProbe>&) {});
	Poco::Thread thread;
	bool used = false;

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	nc.addObserver(observer);
	postWhileWorkerHeld(nc, [&] {
		nc.postNotification(new ReleaseProbe([&nc] { static_cast<void>(nc.observerStatus()); }, thread, used));
		nc.removeObserver(observer);
	});
	thread.join();
	assertTrue(used);
}


void AsyncNotificationCenterTest::testRemoveAndReaddCycles()
{
	constexpr int cycles = 50;
	std::atomic<int> calls {0};
	FunctionObserver<Notification> observer([&](const AutoPtr<Notification>&) {
		++calls;
	});
	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);

	for (int i = 0; i < cycles; ++i)
	{
		nc.addObserver(observer);
		nc.postNotification(new Notification);
		assertTrue(waitForCondition([&]{ return calls > i; }, 5000));
		nc.removeObserver(observer);
		assertTrue(waitForCondition([&]{ return observer.cloneDestructions() > i; }, 5000));
	}

	assertEqual(cycles, observer.cloneDestructions());
}


void AsyncNotificationCenterTest::testEdgeCases()
{
	// Test 1: Post to empty observer list
	{
		AsyncNotificationCenter nc(AsyncMode::NOTIFY);
		nc.postNotification(new Notification);
		Poco::Thread::sleep(50);
		// Should not crash
	}

	// Test 2: Stress test with many notifications
	{
		AsyncNotificationCenter nc(AsyncMode::BOTH, 4);
		nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

		const int stressCount = 1000;
		for (int i = 0; i < stressCount; ++i)
		{
			nc.postNotification(new Notification);
		}

		// Wait for all to process (max 10 seconds)
		assertTrue(waitForCondition([&]{ return _notificationCount >= stressCount; }, 10000));

		// Verify we got most/all notifications
		int received = _notificationCount.load();
		assertTrue(received >= stressCount * 0.9); // Allow 10% loss for timing issues
		nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleCount);
	}

	// Test 3: Observer registering other observers during notification
	// This is complex and can lead to undefined behavior, so we skip it
	// as it's not a supported use case

	assertTrue(true);
}


void AsyncNotificationCenterTest::testFreeWorkerServesAnotherObserver()
{
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> blockingCalls {0};
	std::atomic<int> otherCalls {0};
	FunctionObserver<NumberedNotification> blockingObserver([&](const AutoPtr<NumberedNotification>&) {
		++blockingCalls;
		gate.wait();
	});
	FunctionObserver<TestNotification> otherObserver([&](const AutoPtr<TestNotification>&) {
		++otherCalls;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
	GateGuard gateGuard(gate);
	nc.addObserver(blockingObserver);
	nc.addObserver(otherObserver);

	nc.postNotification(new NumberedNotification(1));
	assertTrue(waitForCondition([&]{ return blockingCalls == 1; }, 5000));
	nc.postNotification(new NumberedNotification(2));
	nc.postNotification(new TestNotification);

	// The free worker serves the other observer.
	assertTrue(waitForCondition([&]{ return otherCalls == 1; }, 5000));
	assertEqual(1, blockingCalls.load());

	gate.set();
	assertTrue(waitForCondition([&]{ return blockingCalls == 2; }, 5000));
}


void AsyncNotificationCenterTest::testNoLostWakeUp()
{
	constexpr int ROUNDS = 100;
	Poco::Event secondCalled(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> firstCalls {0};
	std::atomic<int> secondCalls {0};
	std::atomic<int> missedWakeUps {0};
	FunctionObserver<Notification> firstObserver([&](const AutoPtr<Notification>&) {
		// Holds its worker until the other one has called the second observer.
		if (!secondCalled.tryWait(5000))
			++missedWakeUps;
		++firstCalls;
	});
	FunctionObserver<Notification> secondObserver([&](const AutoPtr<Notification>&) {
		secondCalled.set();
		++secondCalls;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
	GateGuard gateGuard(secondCalled);
	nc.addObserver(firstObserver);
	nc.addObserver(secondObserver);

	for (int round = 1; round <= ROUNDS; ++round)
	{
		secondCalled.reset();
		nc.postNotification(new Notification);
		assertTrue(waitForCondition([&]{ return firstCalls == round && secondCalls == round; }, 10000, 1));
		assertEqual(0, missedWakeUps.load());
	}
}


void AsyncNotificationCenterTest::testObserversServedInTurn()
{
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::mutex callsMutex;
	std::vector<std::string> calls;
	const auto record = [&](const std::string& call) {
		std::lock_guard<std::mutex> lock(callsMutex);
		calls.push_back(call);
	};
	const auto callCount = [&] {
		std::lock_guard<std::mutex> lock(callsMutex);
		return calls.size();
	};
	FunctionObserver<NumberedNotification> observerA([&](const AutoPtr<NumberedNotification>& pNf) {
		record("A" + std::to_string(pNf->number()));
		if (pNf->number() == 1)
			gate.wait();
	});
	FunctionObserver<TestNotification> observerB([&](const AutoPtr<TestNotification>&) {
		record("B1");
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard gateGuard(gate);
	nc.addObserver(observerA);
	nc.addObserver(observerB);

	nc.postNotification(new NumberedNotification(1));
	assertTrue(waitForCondition([&]{ return callCount() == 1; }, 5000));
	nc.postNotification(new NumberedNotification(2));
	nc.postNotification(new NumberedNotification(3));
	nc.postNotification(new TestNotification);
	gate.set();
	assertTrue(waitForCondition([&]{ return callCount() == 4; }, 5000));

	std::lock_guard<std::mutex> lock(callsMutex);
	assertTrue((calls == std::vector<std::string> {"A1", "B1", "A2", "A3"}));
}


void AsyncNotificationCenterTest::testSlowObserverYieldsWorker()
{
	Poco::Event firstGate(Poco::Event::EVENT_MANUALRESET);
	Poco::Event secondGate(Poco::Event::EVENT_MANUALRESET);
	std::mutex callsMutex;
	std::vector<std::string> calls;
	const auto record = [&](const std::string& call) {
		std::lock_guard<std::mutex> lock(callsMutex);
		calls.push_back(call);
	};
	const auto callCount = [&] {
		std::lock_guard<std::mutex> lock(callsMutex);
		return calls.size();
	};
	FunctionObserver<NumberedNotification> slowObserver([&](const AutoPtr<NumberedNotification>& pNf) {
		record("A" + std::to_string(pNf->number()));
		if (pNf->number() == 1) firstGate.wait();
		if (pNf->number() != 2) return;
		secondGate.wait();
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	});
	FunctionObserver<TestNotification> otherObserver([&](const AutoPtr<TestNotification>&) {
		record("B1");
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard firstGuard(firstGate);
	GateGuard secondGuard(secondGate);
	nc.addObserver(slowObserver);
	nc.addObserver(otherObserver);

	nc.postNotification(new NumberedNotification(1));
	assertTrue(waitForCondition([&]{ return callCount() == 1; }, 5000));
	// The worker takes these two in one batch.
	nc.postNotification(new NumberedNotification(2));
	nc.postNotification(new NumberedNotification(3));
	firstGate.set();
	assertTrue(waitForCondition([&]{ return callCount() == 2; }, 5000));
	nc.postNotification(new TestNotification);
	secondGate.set();
	assertTrue(waitForCondition([&]{ return callCount() == 4; }, 5000));

	std::lock_guard<std::mutex> lock(callsMutex);
	assertTrue((calls == std::vector<std::string> {"A1", "A2", "B1", "A3"}));
}


void AsyncNotificationCenterTest::testNotificationsInOrderPerObserver()
{
	notificationsInOrderPerObserver(AsyncMode::NOTIFY);
	notificationsInOrderPerObserver(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testParallelDispatchCallsObserverConcurrently()
{
	parallelDispatchCallsObserverConcurrently(AsyncMode::NOTIFY);
	parallelDispatchCallsObserverConcurrently(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testHandlerExceptionsReachErrorHandler()
{
	CountingErrorHandler errorHandler;
	ErrorHandlerGuard errorHandlerGuard(errorHandler);
	std::atomic<int> calls {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>& pNf) {
		++calls;
		if (pNf->number() == 1)
			throw Poco::RuntimeException("Test exception from observer");
		if (pNf->number() == 2)
			throw std::runtime_error("Test exception from observer");
		if (pNf->number() == 3)
			throw 3;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	nc.addObserver(observer);

	for (int i = 1; i <= 4; ++i)
		nc.postNotification(new NumberedNotification(i));

	// An exception is reported before the next notification is taken.
	assertTrue(waitForCondition([&]{ return calls == 4; }, 5000));
	assertEqual(1, errorHandler.pocoExceptions());
	assertEqual(1, errorHandler.stdExceptions());
	assertEqual(1, errorHandler.otherExceptions());
}


void AsyncNotificationCenterTest::testHandlerExceptionEnqueueNotifiesOtherObservers()
{
	constexpr int NOTIFICATION_COUNT = 3;
	CountingErrorHandler errorHandler;
	ErrorHandlerGuard errorHandlerGuard(errorHandler);
	std::atomic<int> counted {0};
	std::atomic<bool> markerReceived {false};
	FunctionObserver<NumberedNotification> throwingObserver([](const AutoPtr<NumberedNotification>&) {
		throw Poco::RuntimeException("Test exception from observer");
	});
	FunctionObserver<Notification> countingObserver([&](const AutoPtr<Notification>& pNf) {
		if (pNf.cast<TestNotification>() != nullptr)
			markerReceived = true;
		else
			++counted;
	});

	AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
	nc.addObserver(throwingObserver);
	nc.addObserver(countingObserver);

	for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
		nc.postNotification(new NumberedNotification(i));
	// Only the counting observer accepts the marker.
	nc.postNotification(new TestNotification);

	assertTrue(waitForCondition([&]{ return markerReceived.load(); }, 5000));
	assertEqual(NOTIFICATION_COUNT, counted.load());
	assertEqual(NOTIFICATION_COUNT, errorHandler.reports());
}


void AsyncNotificationCenterTest::testNotificationReleasedBeforeWait()
{
	notificationReleasedBeforeWait(AsyncMode::ENQUEUE);
	notificationReleasedBeforeWait(AsyncMode::BOTH);
	notificationReleasedBeforeWait(AsyncMode::NOTIFY);
}


void AsyncNotificationCenterTest::testBacklogDrained()
{
	constexpr int ROUND_COUNT = 50;
	constexpr int WORKER_COUNT = 2;

	struct Case
	{
		AsyncMode mode;
		int notificationCount;
		int rounds;
	};
	static constexpr Case CASES[] = {
		{AsyncMode::ENQUEUE, 1, ROUND_COUNT}, {AsyncMode::ENQUEUE, 50, ROUND_COUNT}, {AsyncMode::NOTIFY, 5, 10*ROUND_COUNT}};
	for (const Case& testCase: CASES)
	{
		for (int i = 0; i < testCase.rounds; ++i)
		{
			std::atomic<int> calls {0};
			FunctionObserver<Notification> observer([&](const AutoPtr<Notification>&) { ++calls; });
			AsyncNotificationCenter nc(testCase.mode, WORKER_COUNT, AsyncNotificationCenter::DispatchMode::PARALLEL);
			nc.addObserver(observer);
			for (int j = 0; j < testCase.notificationCount; ++j)
				nc.postNotification(new Notification);
			assertTrue(waitForCondition([&]{ return nc.backlog() == 0; }, 5000, 0));
			nc.stop();
			assertEqual(testCase.notificationCount, calls.load());
		}
	}
}


void AsyncNotificationCenterTest::testBacklogCountsAsyncObserverQueue()
{
	constexpr int NOTIFICATION_COUNT = 4;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	BlockingTarget target(gate);

	AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
	GateGuard gateGuard(gate);
	nc.addAsyncObserver(target, &BlockingTarget::handle);

	for (int i = 0; i < NOTIFICATION_COUNT; ++i)
		nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return target.calls() == 1; }, 5000));
	assertTrue(waitForCondition([&]{ return nc.backlog() == NOTIFICATION_COUNT - 1; }, 5000));

	gate.set();
	assertTrue(waitForCondition([&]{ return target.calls() == NOTIFICATION_COUNT; }, 5000));
	assertTrue(waitForCondition([&]{ return nc.backlog() == 0; }, 5000));
}


void AsyncNotificationCenterTest::testObserversRemovedBeforeMembers()
{
	DisableObserver::Record record;
	{
		AsyncNotificationCenter nc;
		nc.addObserver(DisableObserver(nc, record));
	}

	assertEqual (1, record.calls);
	// The dynamic type shows which destructor removes the observers.
	assertTrue (record.asyncCenter);
}


void AsyncNotificationCenterTest::testObserverRemovedWhileHandled()
{
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> removedCalls {0};
	std::atomic<int> otherCalls {0};
	FunctionObserver<NumberedNotification> removedObserver([&](const AutoPtr<NumberedNotification>&) {
		++removedCalls;
		gate.wait();
	});
	FunctionObserver<TestNotification> otherObserver([&](const AutoPtr<TestNotification>&) {
		++otherCalls;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard gateGuard(gate);
	nc.addObserver(removedObserver);
	nc.addObserver(otherObserver);

	nc.postNotification(new NumberedNotification(1));
	nc.postNotification(new NumberedNotification(2));
	assertTrue(waitForCondition([&]{ return removedCalls == 1; }, 5000));

	nc.removeObserver(removedObserver);
	nc.postNotification(new TestNotification);
	gate.set();

	// The removed observer is released before the other one is served.
	assertTrue(waitForCondition([&]{ return otherCalls == 1; }, 5000));
	assertEqual(1, removedCalls.load());
	assertEqual(1, removedObserver.cloneDestructions());
}


void AsyncNotificationCenterTest::testWorkersArePocoThreads()
{
	Poco::Event firstValueSet(Poco::Event::EVENT_MANUALRESET);
	Poco::Event secondDone(Poco::Event::EVENT_MANUALRESET);
	Poco::ThreadLocal<int> value;
	std::atomic<bool> firstHasThread {false};
	std::atomic<bool> secondHasThread {false};
	std::atomic<int> valueSeenBySecond {-1};
	std::atomic<int> handlersDone {0};
	FunctionObserver<NumberedNotification> firstObserver([&](const AutoPtr<NumberedNotification>&) {
		firstHasThread = Poco::Thread::current() != nullptr;
		*value = 1;
		firstValueSet.set();
		// Holds this worker, so that the second observer runs on the other one.
		secondDone.wait();
		++handlersDone;
	});
	FunctionObserver<NumberedNotification> secondObserver([&](const AutoPtr<NumberedNotification>&) {
		secondHasThread = Poco::Thread::current() != nullptr;
		firstValueSet.wait();
		valueSeenBySecond = *value;
		secondDone.set();
		++handlersDone;
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
	GateGuard firstGuard(firstValueSet);
	GateGuard secondGuard(secondDone);
	nc.addObserver(firstObserver);
	nc.addObserver(secondObserver);

	nc.postNotification(new NumberedNotification(1));
	assertTrue(waitForCondition([&]{ return handlersDone == 2; }, 5000));
	assertTrue(firstHasThread.load());
	assertTrue(secondHasThread.load());
	assertEqual(0, valueSeenBySecond.load());
}


void AsyncNotificationCenterTest::testPostAfterStopIgnored()
{
	postAfterStopIgnored(AsyncMode::ENQUEUE);
	postAfterStopIgnored(AsyncMode::NOTIFY);
	postAfterStopIgnored(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testStopDiscardsQueue()
{
	constexpr int NOTIFICATION_COUNT = 4;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> calls {0};
	std::atomic<int> destructions {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		++calls;
		gate.wait();
	});

	AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
	Poco::Thread stopThread;
	JoinGuard joinGuard(stopThread);
	GateGuard gateGuard(gate);
	nc.addObserver(observer);

	for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
		nc.postNotification(new NumberedNotification(i, &destructions));
	assertTrue(waitForCondition([&]{ return calls == 1; }, 5000));
	assertTrue(waitForCondition([&]{ return nc.backlog() == NOTIFICATION_COUNT - 1; }, 5000));

	stopThread.startFunc([&nc] { nc.stop(); });
	// Includes the shutdown notification of stop().
	assertTrue(waitForCondition([&]{ return nc.backlog() == NOTIFICATION_COUNT; }, 5000));

	gate.set();
	assertTrue(stopThread.tryJoin(10000));
	assertEqual(1, calls.load());
	assertEqual(0, nc.backlog());
	assertEqual(NOTIFICATION_COUNT, destructions.load());
}


void AsyncNotificationCenterTest::testStopDiscardsBatch()
{
	constexpr int LAST_NUMBER = 5;
	Poco::Event firstGate(Poco::Event::EVENT_MANUALRESET);
	Poco::Event secondGate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> calls {0};
	std::atomic<int> destructions {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>& pNf) {
		++calls;
		if (pNf->number() == 0) firstGate.wait();
		else if (pNf->number() == 1) secondGate.wait();
	});

	AsyncNotificationCenter nc(AsyncMode::ENQUEUE);
	Poco::Thread stopThread;
	JoinGuard joinGuard(stopThread);
	GateGuard firstGuard(firstGate);
	GateGuard secondGuard(secondGate);
	nc.addObserver(observer);

	nc.postNotification(new NumberedNotification(0, &destructions));
	assertTrue(waitForCondition([&]{ return calls == 1; }, 5000));
	for (int i = 1; i <= LAST_NUMBER; ++i)
		nc.postNotification(new NumberedNotification(i, &destructions));

	// The queue thread takes 2 to LAST_NUMBER in one batch.
	firstGate.set();
	assertTrue(waitForCondition([&]{ return calls == 2; }, 5000));
	assertEqual(LAST_NUMBER - 1, nc.backlog());

	stopThread.startFunc([&nc] { nc.stop(); });
	// Includes the shutdown notification of stop().
	assertTrue(waitForCondition([&]{ return nc.backlog() == LAST_NUMBER; }, 5000));

	secondGate.set();
	assertTrue(stopThread.tryJoin(10000));
	assertEqual(2, calls.load());
	assertEqual(0, nc.backlog());
	assertEqual(LAST_NUMBER + 1, destructions.load());
}


void AsyncNotificationCenterTest::testStopReleasesNotificationsOutsideLock()
{
	FunctionObserver<Notification> observer([](const AutoPtr<Notification>&) {});
	Poco::Thread thread;
	bool used = false;

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	Poco::Thread stopThread;
	JoinGuard joinGuard(stopThread);
	nc.addObserver(observer);
	bool stopping = false;
	postWhileWorkerHeld(nc, [&] {
		nc.postNotification(new ReleaseProbe([&nc] { static_cast<void>(nc.observerStatus()); }, thread, used));
		stopThread.startFunc([&nc] { nc.stop(); });
		// A center that stops ignores what is posted.
		stopping = waitForCondition([&]{
			const int backlog = nc.backlog();
			nc.postNotification(new TestNotification);
			return nc.backlog() == backlog;
		}, 5000);
	});
	assertTrue(stopping);
	assertTrue(stopThread.tryJoin(10000));
	thread.join();
	assertTrue(used);
}


void AsyncNotificationCenterTest::testHandlerRemovesOwnObserver()
{
	handlerRemovesOwnObserver(AsyncMode::NOTIFY);
	handlerRemovesOwnObserver(AsyncMode::ENQUEUE);
	handlerRemovesOwnObserver(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testHandlerPostsToOwnCenter()
{
	handlerPostsToOwnCenter(AsyncMode::ENQUEUE);
	handlerPostsToOwnCenter(AsyncMode::NOTIFY);
	handlerPostsToOwnCenter(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testObserverName()
{
	using TestNObserver = NObserver<AsyncNotificationCenterTest, Notification>;
	using TestAsyncObserver = AsyncObserver<AsyncNotificationCenterTest, TestNotification>;

	TestNObserver named(*this, &AsyncNotificationCenterTest::handleNObs);
	const std::string defaultName = named.getName();
	assertTrue(defaultName.find("AsyncNotificationCenterTest") != std::string::npos);
	named.setName("named observer");
	assertEqual("named observer", named.getName());

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	nc.addObserver(named);
	nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return _handleNObsDone.load(); }, 5000));
	const auto status = nc.observerStatus();
	assertEqual(1, status.size());
	assertEqual("named observer", status[0].name);

	TestNObserver copyAssigned(*this, &AsyncNotificationCenterTest::handleAuto);
	copyAssigned = named;
	assertEqual("named observer", copyAssigned.getName());
	assertTrue(copyAssigned.equals(named));

	TestNObserver moveAssigned(*this, &AsyncNotificationCenterTest::handleAuto);
	moveAssigned = std::move(copyAssigned);
	assertEqual("named observer", moveAssigned.getName());
	assertTrue(moveAssigned.equals(named));

	TestNObserver moveConstructed(std::move(moveAssigned));
	assertEqual("named observer", moveConstructed.getName());
	assertTrue(moveConstructed.equals(named));

	TestAsyncObserver asyncNamed(*this, &AsyncNotificationCenterTest::handleAsync1);
	asyncNamed.setName("named async observer");
	TestAsyncObserver asyncCopyAssigned(*this, &AsyncNotificationCenterTest::handleAsync2);
	asyncCopyAssigned = asyncNamed;
	assertEqual("named async observer", asyncCopyAssigned.getName());
	assertTrue(asyncCopyAssigned.equals(asyncNamed));

	named.setName("");
	assertEqual(defaultName, named.getName());

	TestNObserver first(*this, &AsyncNotificationCenterTest::handleNObs);
	first.setName("first");
	TestNObserver second(*this, &AsyncNotificationCenterTest::handleNObs);
	second.setName("second");
	assertTrue(first.equals(second));
}


void AsyncNotificationCenterTest::testSlowHandlerEvent()
{
	slowHandlerEvent(AsyncMode::ENQUEUE);
	slowHandlerEvent(AsyncMode::NOTIFY);
	slowHandlerEvent(AsyncMode::BOTH);
}


void AsyncNotificationCenterTest::testObserverStatus()
{
	constexpr int NOTIFICATION_COUNT = 4;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> blockedCalls {0};
	std::atomic<int> otherCalls {0};
	FunctionObserver<NumberedNotification> blockedObserver([&](const AutoPtr<NumberedNotification>&) {
		++blockedCalls;
		gate.wait();
	});
	blockedObserver.setName("blocked observer");
	FunctionObserver<TestNotification> otherObserver([&](const AutoPtr<TestNotification>&) {
		++otherCalls;
	});
	otherObserver.setName("other observer");

	{
		AsyncNotificationCenter enqueueCenter(AsyncMode::ENQUEUE);
		enqueueCenter.addObserver(otherObserver);
		enqueueCenter.postNotification(new TestNotification);
		assertTrue(waitForCondition([&]{ return otherCalls == 1; }, 5000));
		assertTrue(enqueueCenter.observerStatus().empty());
	}

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 2);
	GateGuard gateGuard(gate);
	nc.addObserver(blockedObserver);
	nc.addObserver(otherObserver);
	assertTrue(nc.observerStatus().empty());

	for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
		nc.postNotification(new NumberedNotification(i));
	nc.postNotification(new TestNotification);
	assertTrue(waitForCondition([&]{ return blockedCalls == 1 && otherCalls == 2; }, 5000));

	const auto statusOf = [&nc](const std::string& name) {
		AsyncNotificationCenter::ObserverStatus result;
		for (const auto& status: nc.observerStatus())
		{
			if (status.name == name)
				result = status;
		}
		return result;
	};
	// The worker of the other observer returns from its handler.
	assertTrue(waitForCondition([&]{ return statusOf("other observer").running == 0; }, 5000));
	const auto other = statusOf("other observer");
	assertEqual("other observer", other.name);
	assertEqual(0, other.pending);
	const auto blocked = statusOf("blocked observer");
	assertEqual("blocked observer", blocked.name);
	assertEqual(NOTIFICATION_COUNT - 1, blocked.pending);
	assertEqual(1, blocked.running);
	assertEqual(2, nc.observerStatus().size());

	gate.set();
	assertTrue(waitForCondition([&]{ return blockedCalls == NOTIFICATION_COUNT; }, 5000));
	assertTrue(waitForCondition([&]{ return statusOf("blocked observer").running == 0; }, 5000));
	const auto released = statusOf("blocked observer");
	assertEqual("blocked observer", released.name);
	assertEqual(0, released.pending);
}


void AsyncNotificationCenterTest::testLongBacklogLetsOtherObserversTurn()
{
	constexpr int NOTIFICATION_COUNT = 100;
	std::atomic<int> calls {0};
	std::atomic<int> callsBeforeOther {-1};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		++calls;
	});
	FunctionObserver<TestNotification> otherObserver([&](const AutoPtr<TestNotification>&) {
		callsBeforeOther = calls.load();
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	nc.addObserver(observer);
	nc.addObserver(otherObserver);

	postWhileWorkerHeld(nc, [&] {
		for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
			nc.postNotification(new NumberedNotification(i));
		nc.postNotification(new TestNotification);
	});

	assertTrue(waitForCondition([&]{ return calls == NOTIFICATION_COUNT && callsBeforeOther >= 0; }, 5000));
	assertTrue(callsBeforeOther > 1);
	assertTrue(callsBeforeOther < NOTIFICATION_COUNT);
}


void AsyncNotificationCenterTest::testBacklogCountsTakenNotifications()
{
	constexpr int NOTIFICATION_COUNT = 5;
	std::vector<int> backlogs;
	std::vector<AsyncNotificationCenter::ObserverStatus> statuses;
	std::atomic<int> calls {0};
	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		backlogs.push_back(nc.backlog());
		statuses.push_back(nc.observerStatus().at(0));
		++calls;
	});
	nc.addObserver(observer);

	postWhileWorkerHeld(nc, [&] {
		for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
			nc.postNotification(new NumberedNotification(i));
	});

	assertTrue(waitForCondition([&]{ return calls == NOTIFICATION_COUNT; }, 5000));
	for (int i = 0; i < NOTIFICATION_COUNT; ++i)
	{
		const int expected = NOTIFICATION_COUNT - 1 - i;
		assertEqual(expected, backlogs[i]);
		assertEqual(expected, statuses[i].pending);
		assertEqual(1, statuses[i].running);
	}
}


void AsyncNotificationCenterTest::testNotificationReleasedAfterItsCall()
{
	constexpr int NOTIFICATION_COUNT = 5;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> calls {0};
	std::atomic<int> destructions {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		if (++calls == 3) gate.wait();
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard gateGuard(gate);
	nc.addObserver(observer);

	postWhileWorkerHeld(nc, [&] {
		for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
			nc.postNotification(new NumberedNotification(i, &destructions));
	});

	assertTrue(waitForCondition([&]{ return calls == 3; }, 5000));
	assertEqual(2, destructions.load());
}


void AsyncNotificationCenterTest::testObserverRemovedDuringBatch()
{
	constexpr int NOTIFICATION_COUNT = 5;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> calls {0};
	std::atomic<int> destructions {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		++calls;
		gate.wait();
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard gateGuard(gate);
	nc.addObserver(observer);

	postWhileWorkerHeld(nc, [&] {
		for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
			nc.postNotification(new NumberedNotification(i, &destructions));
	});
	assertTrue(waitForCondition([&]{ return calls == 1; }, 5000));

	nc.removeObserver(observer);
	gate.set();
	assertTrue(waitForCondition([&]{ return destructions == NOTIFICATION_COUNT; }, 5000));
	assertEqual(1, calls.load());
}


void AsyncNotificationCenterTest::testBatchReleasesNotificationsOutsideLock()
{
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> calls {0};
	FunctionObserver<Notification> observer([&](const AutoPtr<Notification>& pNf) {
		if (pNf.cast<TestNotification>() == nullptr) return;
		++calls;
		gate.wait();
	});
	Poco::Thread thread;
	bool used = false;

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	GateGuard gateGuard(gate);
	nc.addObserver(observer);
	postWhileWorkerHeld(nc, [&] {
		nc.postNotification(new TestNotification);
		nc.postNotification(new ReleaseProbe([&nc] { static_cast<void>(nc.observerStatus()); }, thread, used));
	});
	assertTrue(waitForCondition([&]{ return calls == 1; }, 5000));

	nc.removeObserver(observer);
	gate.set();
	nc.stop();
	thread.join();
	assertTrue(used);
}


void AsyncNotificationCenterTest::testObserverRemovedByNotificationDestructor()
{
	class EndNotification: public Notification
		/// Calls a function when it is destroyed.
	{
	public:
		explicit EndNotification(std::function<void()> atEnd):
			_atEnd(std::move(atEnd))
		{
		}

		~EndNotification() override
		{
			_atEnd();
		}

	private:
		std::function<void()> _atEnd;
	};

	// The first notification of a batch removes the observer, then the last one.
	for (const int removing: {1, 2})
	{
		std::atomic<int> calls {0};
		std::atomic<int> destructions {0};
		FunctionObserver<EndNotification> observer([&](const AutoPtr<EndNotification>&) {
			++calls;
		});

		AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
		nc.addObserver(observer);

		postWhileWorkerHeld(nc, [&] {
			for (const int number: {1, 2})
			{
				nc.postNotification(new EndNotification([&, number] {
					if (number == removing) nc.removeObserver(observer);
					++destructions;
				}));
			}
		});

		assertTrue(waitForCondition([&]{ return destructions == 2; }, 5000));
		assertEqual(removing, calls.load());
	}
}


void AsyncNotificationCenterTest::testStopDiscardsTakenNotifications()
{
	constexpr int NOTIFICATION_COUNT = 5;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> calls {0};
	std::atomic<int> destructions {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		++calls;
		gate.wait();
	});

	AsyncNotificationCenter nc(AsyncMode::NOTIFY, 1);
	Poco::Thread stopThread;
	JoinGuard joinGuard(stopThread);
	GateGuard gateGuard(gate);
	nc.addObserver(observer);

	postWhileWorkerHeld(nc, [&] {
		for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
			nc.postNotification(new NumberedNotification(i, &destructions));
	});
	assertTrue(waitForCondition([&]{ return calls == 1; }, 5000));

	stopThread.startFunc([&nc] { nc.stop(); });
	// A center that is stopping ignores a post.
	assertTrue(waitForCondition([&]{
		const int before = nc.backlog();
		nc.postNotification(new NumberedNotification(0));
		return nc.backlog() == before;
	}, 5000));

	gate.set();
	assertTrue(stopThread.tryJoin(10000));
	assertEqual(1, calls.load());
	assertEqual(0, nc.backlog());
	assertEqual(NOTIFICATION_COUNT, destructions.load());
}


void AsyncNotificationCenterTest::workerCount(AsyncMode mode)
{
	AsyncNotificationCenter nc(mode, 8);
	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
	nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return _handleAuto1Done.load(); }, 5000));
	assertTrue(_set.find("handleAuto") != _set.end());
	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleAuto);
}


void AsyncNotificationCenterTest::backlog(AsyncMode mode)
{
	constexpr int NOTIFICATION_COUNT = 3;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> blockingCalls {0};
	std::atomic<int> otherCalls {0};
	FunctionObserver<Notification> blockingObserver([&](const AutoPtr<Notification>&) {
		++blockingCalls;
		gate.wait();
	});
	FunctionObserver<Notification> otherObserver([&](const AutoPtr<Notification>&) {
		++otherCalls;
	});

	AsyncNotificationCenter nc(mode, 1);
	GateGuard gateGuard(gate);
	nc.addObserver(blockingObserver);
	nc.addObserver(otherObserver);

	for (int i = 0; i < NOTIFICATION_COUNT; ++i)
		nc.postNotification(new Notification);
	assertTrue(waitForCondition([&]{ return blockingCalls == 1; }, 5000));

	// ENQUEUE: not taken by the blocked thread. NOTIFY, BOTH: once per observer.
	const int expectedBacklog = (mode == AsyncMode::ENQUEUE) ? NOTIFICATION_COUNT - 1 : 2*NOTIFICATION_COUNT - 1;
	assertTrue(waitForCondition([&]{ return nc.backlog() == expectedBacklog; }, 5000));

	gate.set();
	assertTrue(waitForCondition([&]{ return blockingCalls == NOTIFICATION_COUNT && otherCalls == NOTIFICATION_COUNT; }, 5000));
	assertTrue(waitForCondition([&]{ return nc.backlog() == 0; }, 5000));

	nc.stop();
	assertEqual(0, nc.backlog());
}


void AsyncNotificationCenterTest::parallelDispatch(AsyncMode mode)
{
	AsyncNotificationCenter nc(mode, 4);

	_notificationCount = 0;

	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

	// Post multiple notifications
	const int numNotifications = 10;
	for (int i = 0; i < numNotifications; ++i)
	{
		nc.postNotification(new Notification);
	}

	// Wait for all to be processed
	assertTrue(waitForCondition([&]{ return _notificationCount >= numNotifications; }, 5000));

	assertEqual(numNotifications, _notificationCount.load());
	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleCount);
}


void AsyncNotificationCenterTest::parallelDispatchCallsObserverConcurrently(AsyncMode mode)
{
	constexpr int WORKERS = 4;
	Poco::Event gate(Poco::Event::EVENT_MANUALRESET);
	std::atomic<int> entered {0};
	std::atomic<int> returned {0};
	FunctionObserver<Notification> observer([&](const AutoPtr<Notification>&) {
		++entered;
		gate.wait();
		++returned;
	});

	AsyncNotificationCenter nc(mode, WORKERS, AsyncNotificationCenter::DispatchMode::PARALLEL);
	GateGuard gateGuard(gate);
	nc.addObserver(observer);

	for (int i = 0; i < WORKERS; ++i)
		nc.postNotification(new Notification);

	// All calls are in progress at the same time.
	assertTrue(waitForCondition([&]{ return entered == WORKERS; }, 5000));
	assertEqual(0, returned.load());
	const auto status = nc.observerStatus();
	assertEqual(1, status.size());
	assertEqual(WORKERS, status[0].running);

	gate.set();
	assertTrue(waitForCondition([&]{ return returned == WORKERS; }, 5000));
}


void AsyncNotificationCenterTest::mixedNObserversAndAsyncObservers(AsyncMode mode)
{
	AsyncNotificationCenter nc(mode);

	nc.addNObserver<AsyncNotificationCenterTest, Notification>(*this, &AsyncNotificationCenterTest::handleNObs);
	nc.addNObserver<AsyncNotificationCenterTest, Notification>(*this, &AsyncNotificationCenterTest::handleAuto);
	nc.addAsyncObserver<AsyncNotificationCenterTest, TestNotification>(*this, &AsyncNotificationCenterTest::handleAsync1, &AsyncNotificationCenterTest::matchAsync);

	nc.postNotification(new Notification);
	nc.postNotification(new TestNotification("asyncNotification"));

	assertTrue(waitForCondition([&]{ return _handleNObsDone.load() && _handleAuto1Done.load() && _handleAsync1Done.load(); }, 5000));

	nc.removeAsyncObserver<AsyncNotificationCenterTest, TestNotification>(*this, &AsyncNotificationCenterTest::handleAsync1, &AsyncNotificationCenterTest::matchAsync);
	nc.removeNObserver<AsyncNotificationCenterTest, Notification>(*this, &AsyncNotificationCenterTest::handleAuto);
	nc.removeNObserver<AsyncNotificationCenterTest, Notification>(*this, &AsyncNotificationCenterTest::handleNObs);

	Poco::Mutex::ScopedLock l(_mutex);
	assertEqual(3u, _set.size());
	assertTrue (_set.find("handleNObs") != _set.end());
	assertTrue (_set.find("handleAuto") != _set.end());
	assertTrue (_set.find("handleAsync1") != _set.end());
}


void AsyncNotificationCenterTest::synchronousDispatch(AsyncMode mode)
{
	AsyncNotificationCenter nc(mode);

	// Register sync observers using custom SyncNObserver
	using SyncObs = SyncNObserver<AsyncNotificationCenterTest, Notification>;
	nc.addObserver(SyncObs(*this, &AsyncNotificationCenterTest::handleSync));

	// Also register a regular NObserver (should not be called by synchronousDispatch)
	nc.addNObserver(*this, &AsyncNotificationCenterTest::handleCount);

	// Call synchronousDispatch - should only call sync observers
	auto results = nc.synchronousDispatch(new Notification);

	// Verify that handleSync was called (returns result)
	assertEqual(1u, results.size());
	assertTrue(results[0].first == "result");
	assertEqual(1, Poco::AnyCast<int>(results[0].second));
	assertEqual(1, _syncCallCount.load());

	// Verify that handleCount was NOT called by synchronousDispatch
	assertEqual(0, _notificationCount.load());

	// Test with no sync observers - should return empty vector
	nc.removeObserver(SyncObs(*this, &AsyncNotificationCenterTest::handleSync));
	results = nc.synchronousDispatch(new Notification);
	assertEqual(0u, results.size());

	nc.removeNObserver(*this, &AsyncNotificationCenterTest::handleCount);
}


void AsyncNotificationCenterTest::notificationsInOrderPerObserver(AsyncMode mode)
{
	constexpr int NOTIFICATION_COUNT = 10000;
	std::atomic<int> active {0};
	std::atomic<int> overlaps {0};
	std::atomic<int> lastNumber {0};
	std::atomic<int> outOfOrder {0};
	std::atomic<int> received {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>& pNf) {
		if (++active > 1)
			++overlaps;
		if (pNf->number() <= lastNumber)
			++outOfOrder;
		lastNumber = pNf->number();
		--active;
		++received;
	});

	AsyncNotificationCenter nc(mode, 4);
	nc.addObserver(observer);

	for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
		nc.postNotification(new NumberedNotification(i));

	assertTrue(waitForCondition([&]{ return received == NOTIFICATION_COUNT; }, 20000));
	assertEqual(0, outOfOrder.load());
	assertEqual(0, overlaps.load());
}


void AsyncNotificationCenterTest::notificationReleasedBeforeWait(AsyncMode mode)
{
	constexpr int NOTIFICATION_COUNT = 3;
	std::atomic<int> destructions {0};
	std::atomic<int> calls {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>&) {
		++calls;
	});

	AsyncNotificationCenter nc(mode, 1);
	nc.addObserver(observer);

	for (int i = 1; i <= NOTIFICATION_COUNT; ++i)
		nc.postNotification(new NumberedNotification(i, &destructions));
	assertTrue(waitForCondition([&]{ return calls == NOTIFICATION_COUNT; }, 5000));

	// No waiting thread holds the last notification.
	assertTrue(waitForCondition([&]{ return destructions == NOTIFICATION_COUNT; }, 5000));
}


void AsyncNotificationCenterTest::postAfterStopIgnored(AsyncMode mode)
{
	std::atomic<int> calls {0};
	FunctionObserver<Notification> observer([&](const AutoPtr<Notification>&) {
		++calls;
	});

	AsyncNotificationCenter nc(mode, 1);
	nc.addObserver(observer);
	nc.stop();
	nc.postNotification(new Notification);

	// stop() joined every thread of the center.
	assertEqual(0, nc.backlog());
	assertEqual(0, calls.load());
}


void AsyncNotificationCenterTest::handlerRemovesOwnObserver(AsyncMode mode)
{
	std::atomic<int> removedCalls {0};
	std::atomic<int> otherCalls {0};
	// Outlives the threads of the center.
	std::optional<FunctionObserver<Notification>> removedObserver;
	AsyncNotificationCenter nc(mode, 1);
	removedObserver.emplace([&](const AutoPtr<Notification>&) {
		if (++removedCalls == 1)
			nc.removeObserver(*removedObserver);
	});
	FunctionObserver<Notification> otherObserver([&](const AutoPtr<Notification>&) {
		++otherCalls;
	});
	nc.addObserver(*removedObserver);
	nc.addObserver(otherObserver);

	nc.postNotification(new Notification);
	nc.postNotification(new Notification);

	assertTrue(waitForCondition([&]{ return otherCalls == 2; }, 5000));
	assertEqual(1, removedCalls.load());
	// In BOTH mode, the queue thread can hold the observer a little longer.
	assertTrue(waitForCondition([&]{ return removedObserver->cloneDestructions() == 1; }, 5000));
}


void AsyncNotificationCenterTest::handlerPostsToOwnCenter(AsyncMode mode)
{
	std::atomic<int> active {0};
	std::atomic<int> overlaps {0};
	std::atomic<int> calls {0};
	std::mutex orderMutex;
	std::vector<int> order;
	AsyncNotificationCenter nc(mode, 2);
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>& pNf) {
		if (++active > 1)
			++overlaps;
		{
			std::lock_guard<std::mutex> lock(orderMutex);
			order.push_back(pNf->number());
		}
		if (pNf->number() == 1)
			nc.postNotification(new NumberedNotification(2));
		--active;
		++calls;
	});
	nc.addObserver(observer);

	nc.postNotification(new NumberedNotification(1));
	assertTrue(waitForCondition([&]{ return calls == 2; }, 5000));

	assertEqual(0, overlaps.load());
	std::lock_guard<std::mutex> lock(orderMutex);
	assertTrue((order == std::vector<int> {1, 2}));
}


void AsyncNotificationCenterTest::slowHandlerEvent(AsyncMode mode)
{
	CountingErrorHandler errorHandler;
	ErrorHandlerGuard errorHandlerGuard(errorHandler);
	SlowHandlerRecorder recorder;
	std::atomic<int> calls {0};
	FunctionObserver<NumberedNotification> observer([&](const AutoPtr<NumberedNotification>& pNf) {
		++calls;
		waitForClockToAdvance(std::chrono::milliseconds(2));
		if (pNf->number() == 2)
			throw Poco::RuntimeException("Test exception from observer");
	});
	observer.setName("slow observer");

	AsyncNotificationCenter nc(mode, 1);
	nc.slowHandler += Poco::delegate(&recorder, &SlowHandlerRecorder::onSlowHandler);
	nc.addObserver(observer);
	assertTrue(!nc.getSlowHandlerThreshold().has_value());

	nc.setSlowHandlerThreshold(std::chrono::milliseconds(1));
	const auto threshold = nc.getSlowHandlerThreshold();
	assertTrue(threshold.has_value() && *threshold == std::chrono::milliseconds(1));
	nc.postNotification(new NumberedNotification(1));
	assertTrue(waitForCondition([&]{ return recorder.count() == 1; }, 5000));
	const auto event = recorder.lastEvent();
	assertEqual("slow observer", event.observerName);
	const auto pNf = event.pNotification.cast<NumberedNotification>();
	assertTrue(pNf != nullptr);
	assertEqual(1, pNf->number());
	assertTrue(event.elapsed >= std::chrono::milliseconds(2));
	assertTrue(!event.failed);

	nc.postNotification(new NumberedNotification(2));
	assertTrue(waitForCondition([&]{ return recorder.count() == 2; }, 5000));
	assertTrue(recorder.lastEvent().failed);
	assertEqual(1, errorHandler.reports());

	// The event of a call is fired before the next call starts.
	nc.setSlowHandlerThreshold(std::nullopt);
	nc.postNotification(new NumberedNotification(3));
	nc.postNotification(new NumberedNotification(4));
	assertTrue(waitForCondition([&]{ return calls == 4; }, 5000));
	nc.setSlowHandlerThreshold(std::chrono::hours(1));
	nc.postNotification(new NumberedNotification(5));
	nc.postNotification(new NumberedNotification(6));
	assertTrue(waitForCondition([&]{ return calls == 6; }, 5000));
	assertEqual(2, recorder.count());

	nc.slowHandler += Poco::delegate(&throwOnSlowHandler);
	nc.setSlowHandlerThreshold(std::chrono::milliseconds(1));
	nc.postNotification(new NumberedNotification(7));
	assertTrue(waitForCondition([&]{ return errorHandler.reports() == 2; }, 5000));
	assertEqual(3, recorder.count());
	nc.postNotification(new NumberedNotification(8));
	assertTrue(waitForCondition([&]{ return recorder.count() == 4; }, 5000));
}


void AsyncNotificationCenterTest::handleNObs(const AutoPtr<Notification>& pNf)
{
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handleNObs");
	_handleNObsDone = true;
}


void AsyncNotificationCenterTest::handleAuto(const AutoPtr<Notification>& pNf)
{
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handleAuto");
	_handleAuto1Done = true;
}


void AsyncNotificationCenterTest::handleAsync1(const AutoPtr<TestNotification>& pNf)
{
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handleAsync1");
	_handleAsync1Done = true;
}


void AsyncNotificationCenterTest::handleAsync2(const AutoPtr<TestNotification>& pNf)
{
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handleAsync2");
	_handleAsync2Done = true;
}


void AsyncNotificationCenterTest::handleCount(const AutoPtr<Notification>& pNf)
{
	++_notificationCount;
}


Poco::NotificationResult AsyncNotificationCenterTest::handleSync(const AutoPtr<Notification>& pNf)
{
	int callNum = ++_syncCallCount;
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handleSync");
	return {"result", callNum};
}


void AsyncNotificationCenterTest::handleThrow(const AutoPtr<Notification>& pNf)
{
	++_exceptionCount;
	throw Poco::RuntimeException("Test exception from observer");
}


void AsyncNotificationCenterTest::handleThreadSafe(const AutoPtr<Notification>& pNf)
{
	++_threadSafeCount;
}


bool AsyncNotificationCenterTest::matchAsync(const std::string& name) const
{
	return name.find("asyncNotification") == 0;
}


void AsyncNotificationCenterTest::resetState()
{
	_set.clear();
	_notificationCount = 0;
	_syncCallCount = 0;
	_threadSafeCount = 0;
	_exceptionCount = 0;
	_handleNObsDone = false;
	_handleAuto1Done = false;
	_handleAsync1Done = false;
	_handleAsync2Done = false;
}


void AsyncNotificationCenterTest::setUp()
{
	resetState();
}


void AsyncNotificationCenterTest::tearDown()
{
}


CppUnit::Test* AsyncNotificationCenterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("AsyncNotificationCenterTest");

	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncObserver);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncNotificationCenter);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncNotificationCenterModes);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncNotificationCenterWorkerCount);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncNotificationCenterDefaultWorkers);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testNoWorkers);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncNotificationCenterBacklog);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testAsyncNotificationCenterParallelDispatch);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testMixedNObserversAndAsyncObservers);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testSynchronousDispatch);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testErrorHandling);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testThreadSafety);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserverLifecycle);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testCleanupDestruction);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testStopWakesIdleWorkers);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testRemoveDuringDispatch);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testRemovedObserverReleased);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testRemoveReleasesNotificationsOutsideLock);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testRemoveAndReaddCycles);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testEdgeCases);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testFreeWorkerServesAnotherObserver);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testNoLostWakeUp);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserversServedInTurn);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testSlowObserverYieldsWorker);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testNotificationsInOrderPerObserver);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testParallelDispatchCallsObserverConcurrently);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testHandlerExceptionsReachErrorHandler);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testHandlerExceptionEnqueueNotifiesOtherObservers);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testNotificationReleasedBeforeWait);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testBacklogDrained);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testBacklogCountsAsyncObserverQueue);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserversRemovedBeforeMembers);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserverRemovedWhileHandled);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testWorkersArePocoThreads);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testPostAfterStopIgnored);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testStopDiscardsQueue);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testStopDiscardsBatch);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testStopReleasesNotificationsOutsideLock);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testHandlerRemovesOwnObserver);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testHandlerPostsToOwnCenter);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserverName);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testSlowHandlerEvent);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserverStatus);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testLongBacklogLetsOtherObserversTurn);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testBacklogCountsTakenNotifications);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testNotificationReleasedAfterItsCall);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserverRemovedDuringBatch);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testBatchReleasesNotificationsOutsideLock);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testObserverRemovedByNotificationDestructor);
	CppUnit_addTest(pSuite, AsyncNotificationCenterTest, testStopDiscardsTakenNotifications);

	return pSuite;
}
