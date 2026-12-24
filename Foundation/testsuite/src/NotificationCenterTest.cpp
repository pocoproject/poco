//
// NotificationCenterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "NotificationCenterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Throws.h"
#include "Poco/NotificationCenter.h"
#include "Poco/AsyncObserver.h"
#include "Poco/NObserver.h"
#include "Poco/AutoPtr.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>


using Poco::AsyncObserver;
using Poco::NotificationCenter;
using Poco::NObserver;
using Poco::Notification;
using Poco::AutoPtr;


class TestNotification: public Notification
{
public:
	TestNotification()
	{}

	explicit TestNotification(const std::string& name):
		Notification(name)
	{}
};


namespace
{
	struct NotifyingTarget
		/// Its handler notifies the observer again, so that the queue of an
		/// AsyncObserver is never empty.
	{
		void handle(const AutoPtr<TestNotification>& pNf)
		{
			called.set();
			AutoPtr<TestNotification> pNext = pNf;
			if (!stop) pObserver->notify(pNext);
		}

		const Poco::AbstractObserver* pObserver {nullptr};
		Poco::Event called;
		std::atomic<bool> stop {false};
	};


	struct NotifiedObserver
		/// An AsyncObserver that is notified without end.
	{
		NotifiedObserver()
		{
			target.pObserver = &observer;
		}

		NotifyingTarget target;
		AsyncObserver<NotifyingTarget, TestNotification> observer {target, &NotifyingTarget::handle};
		Poco::Event disabled;
	};


	struct GatedTarget
		/// Its first call waits for the gate.
	{
		void handle(const AutoPtr<TestNotification>&)
		{
			if (calls++ == 0) gate.wait();
		}

		Poco::Event gate;
		std::atomic<int> calls {0};
	};


	class StartObserver: public Poco::AbstractObserver
		/// Stores in start() whether the center has observers, then fails if
		/// it was made to.
	{
	public:
		StartObserver() = delete;

		StartObserver(const NotificationCenter& center, std::optional<bool>& hasObservers, bool fails):
			_center(center),
			_hasObservers(hasObservers),
			_fails(fails)
		{
		}

		void notify(Notification*) const override
		{
		}

		[[nodiscard]] bool equals(const Poco::AbstractObserver& observer) const override
		{
			return &observer == this;
		}

		[[nodiscard]] bool accepts(const Notification::Ptr&) const override
		{
			return false;
		}

		[[nodiscard]] Poco::AbstractObserver* clone() const override
		{
			return new StartObserver(*this);
		}

		void start() override
		{
			_hasObservers = _center.hasObservers();
			if (_fails) throw Poco::IllegalStateException("not started");
		}

		void disable() override
		{
		}

	private:
		const NotificationCenter& _center;
		std::optional<bool>& _hasObservers;
		bool _fails;
	};


	// Thread to continuously post notifications
	class NotifyRunnable : public Poco::Runnable
	{
	public:
		NotifyRunnable(NotificationCenter& nc, std::atomic<bool>& stop, std::atomic<int>& notificationCount):
			_nc(nc), _stop(stop), _notificationCount(notificationCount)
		{}

		void run() override
		{
			while (!_stop)
			{
				_nc.postNotification(new Notification);
				_notificationCount++;
				Poco::Thread::sleep(20);
			}
		}

	private:
		NotificationCenter& _nc;
		std::atomic<bool>& _stop;
		std::atomic<int>& _notificationCount;
	};


	// Thread to add/remove observers (exercises addObserver/removeObserver)
	class ModifyRunnable : public Poco::Runnable
	{
	public:
		ModifyRunnable(NotificationCenter& nc,
		               NotificationCenterTest& test,
		               std::atomic<bool>& handlerStarted,
		               std::atomic<bool>& stop,
		               std::atomic<int>& addCount,
		               std::atomic<int>& removeCount,
		               std::atomic<bool>& modifyDone):
			_nc(nc), _test(test), _handlerStarted(handlerStarted), _stop(stop),
			_addCount(addCount), _removeCount(removeCount), _modifyDone(modifyDone)
		{}

		void run() override
		{
			// Wait for handler to start
			while (!_handlerStarted && !_stop)
				Poco::Thread::sleep(10);

			NObserver<NotificationCenterTest, Notification> tempObs(_test, &NotificationCenterTest::handleAuto);

			// Repeatedly add and remove observers
			for (int i = 0; i < 10 && !_stop; ++i)
			{
				// Test addObserver - calls start() on observer (now outside lock)
				_nc.addObserver(tempObs);
				_addCount++;
				if (!_nc.hasObserver(tempObs))
				{
					_stop = true; // Signal test failure
					_modifyDone = true;
					return;
				}
				Poco::Thread::sleep(30);

				// Test removeObserver - calls disable() on observer (now outside lock)
				_nc.removeObserver(tempObs);
				_removeCount++;
				if (_nc.hasObserver(tempObs))
				{
					_stop = true; // Signal test failure
					_modifyDone = true;
					return;
				}
				Poco::Thread::sleep(30);
			}

			// Signal that we're done with modifications
			_modifyDone = true;
		}

	private:
		NotificationCenter& _nc;
		NotificationCenterTest& _test;
		std::atomic<bool>& _handlerStarted;
		std::atomic<bool>& _stop;
		std::atomic<int>& _addCount;
		std::atomic<int>& _removeCount;
		std::atomic<bool>& _modifyDone;
	};


	// Thread to test clear() method
	class ClearRunnable : public Poco::Runnable
	{
	public:
		ClearRunnable(NotificationCenter& nc,
		              std::atomic<bool>& handlerStarted,
		              std::atomic<bool>& stop,
		              std::atomic<bool>& clearFailed,
		              std::atomic<bool>& modifyDone):
			_nc(nc), _handlerStarted(handlerStarted), _stop(stop),
			_clearFailed(clearFailed), _modifyDone(modifyDone)
		{}

		void run() override
		{
			// Wait for handler to start
			while (!_handlerStarted && !_stop)
				Poco::Thread::sleep(10);

			// Wait for ModifyRunnable to complete its iterations
			// so we can verify clear() without race conditions
			while (!_modifyDone && !_stop)
				Poco::Thread::sleep(50);

			// Test clear() - calls disable() on all observers (now outside lock)
			_nc.clear();

			// Verify all observers were cleared
			// Safe to check now because ModifyRunnable has finished
			if (_nc.hasObservers() || _nc.countObservers() != 0)
			{
				_clearFailed = true;
				_stop = true;
			}
		}

	private:
		NotificationCenter& _nc;
		std::atomic<bool>& _handlerStarted;
		std::atomic<bool>& _stop;
		std::atomic<bool>& _clearFailed;
		std::atomic<bool>& _modifyDone;
	};
}


NotificationCenterTest::NotificationCenterTest(const std::string& name):
	CppUnit::TestCase(name),
	_handle1Done(false),
	_handleAuto1Done(false),
	_handlerStarted(false),
	_handlerCallCount(0),
	_pNC(nullptr)
{
}


NotificationCenterTest::~NotificationCenterTest()
{
}


void NotificationCenterTest::testNotificationCenter1()
{
	NotificationCenter nc;
	nc.postNotification(new Notification);
}


void NotificationCenterTest::testNotificationCenter3()
{
	NotificationCenter nc;
	NObserver<NotificationCenterTest, Notification> o1(*this, &NotificationCenterTest::handle1);
	NObserver<NotificationCenterTest, Notification> o2(*this, &NotificationCenterTest::handle2);
	nc.addObserver(o1);
	assertTrue (nc.hasObserver(o1));
	nc.addObserver(o2);
	assertTrue (nc.hasObserver(o2));
	assertTrue (nc.hasObservers());
	assertTrue (nc.countObservers() == 2);
	nc.postNotification(new Notification);
	assertTrue (_set.size() == 2);
	assertTrue (_set.find("handle1") != _set.end());
	assertTrue (_set.find("handle2") != _set.end());
	assertTrue (nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle1)));
	assertTrue (!nc.hasObserver(o1));
	assertTrue (!nc.removeObserver(o1));
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle2));
	assertTrue (!nc.hasObserver(o2));
	assertTrue (!nc.hasObservers());
	assertTrue (nc.countObservers() == 0);
}


void NotificationCenterTest::testNotificationCenter4()
{
	NotificationCenter nc;
	NObserver<NotificationCenterTest, Notification> o1(*this, &NotificationCenterTest::handle1);
	NObserver<NotificationCenterTest, Notification> o2(*this, &NotificationCenterTest::handle2);
	nc.addObserver(o1);
	assertTrue (nc.hasObserver(o1));
	nc.addObserver(o2);
	assertTrue (nc.hasObserver(o2));
	nc.postNotification(new Notification);
	assertTrue (_set.size() == 2);
	assertTrue (_set.find("handle1") != _set.end());
	assertTrue (_set.find("handle2") != _set.end());
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle1));
	assertTrue (!nc.hasObserver(o1));
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle2));
	assertTrue (!nc.hasObserver(o2));
	_set.clear();
	nc.postNotification(new Notification);
	assertTrue (_set.empty());
	NObserver<NotificationCenterTest, Notification> o3(*this, &NotificationCenterTest::handle3);
	nc.addObserver(o3);
	assertTrue (nc.hasObserver(o3));
	nc.postNotification(new Notification);
	assertTrue (_set.size() == 1);
	assertTrue (_set.find("handle3") != _set.end());
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle3));
	assertTrue (!nc.hasObserver(o3));
}


void NotificationCenterTest::testNotificationCenter5()
{
	NotificationCenter nc;
	nc.addObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle1));
	nc.addObserver(NObserver<NotificationCenterTest, TestNotification>(*this, &NotificationCenterTest::handleTest));
	nc.postNotification(new Notification);
	assertTrue (_set.size() == 1);
	assertTrue (_set.find("handle1") != _set.end());
	_set.clear();
	nc.postNotification(new TestNotification);
	assertTrue (_set.size() == 2);
	assertTrue (_set.find("handle1") != _set.end());
	assertTrue (_set.find("handleTest") != _set.end());
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle1));
	nc.removeObserver(NObserver<NotificationCenterTest, TestNotification>(*this, &NotificationCenterTest::handleTest));
}


void NotificationCenterTest::testNotificationCenterAuto()
{
	NotificationCenter nc;
	nc.addObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handleAuto));
	nc.postNotification(new Notification);
	assertTrue (_set.size() == 1);
	assertTrue (_set.find("handleAuto") != _set.end());
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handleAuto));
}


void NotificationCenterTest::testMatcherChecksType()
{
	NotificationCenter nc;
	NObserver<NotificationCenterTest, TestNotification> o(*this, &NotificationCenterTest::handleTest,
		[](const std::string& name) { return name == "match"; });
	nc.addObserver(o);
	nc.postNotification(new TestNotification("other"));
	assertTrue (_set.empty());
	nc.postNotification(new Notification("match"));
	assertTrue (_set.empty());
	nc.postNotification(new TestNotification("match"));
	assertTrue (_set.size() == 1);
	assertTrue (_set.contains("handleTest"));
	nc.removeObserver(o);
}


void NotificationCenterTest::testDefaultNotificationCenter()
{
	NotificationCenter& nc = NotificationCenter::defaultCenter();
	nc.addObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle1));
	nc.postNotification(new Notification);
	assertTrue (_set.size() == 1);
	assertTrue (_set.find("handle1") != _set.end());
	nc.removeObserver(NObserver<NotificationCenterTest, Notification>(*this, &NotificationCenterTest::handle1));
}


void NotificationCenterTest::handle1(const AutoPtr<Notification>& pNf)
{
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handle1");
	_handle1Done = true;
}


void NotificationCenterTest::handle2(const AutoPtr<Notification>& pNf)
{
	_set.insert("handle2");
}


void NotificationCenterTest::handle3(const AutoPtr<Notification>& pNf)
{
	_set.insert("handle3");
}


void NotificationCenterTest::handleTest(const AutoPtr<TestNotification>& pNf)
{
	_set.insert("handleTest");
}


void NotificationCenterTest::handleAuto(const AutoPtr<Notification>& pNf)
{
	Poco::Mutex::ScopedLock l(_mutex);
	_set.insert("handleAuto");
	_handleAuto1Done = true;
}


void NotificationCenterTest::handleDeadlock(const AutoPtr<Notification>& pNf)
{
	// Signal that handler has started
	_handlerStarted = true;

	// Count how many times this handler has been called
	int callCount = ++_handlerCallCount;

	// Simulate the deadlock scenario: handler tries to access NotificationCenter
	// while holding the Observer's mutex (via NObserver::handle())
	// This would deadlock if NC methods held the lock while calling observer methods

	// Give other threads a chance to call NC methods
	Poco::Thread::sleep(50);

	// Exercise all NotificationCenter methods that acquire locks while handler
	// is holding Observer mutex. This simulates real-world usage where handlers
	// query and modify the NC.
	if (_pNC)
	{
		NObserver<NotificationCenterTest, Notification> obs(*this, &NotificationCenterTest::handleDeadlock);

		// Test read operations - acquire read lock while holding Observer mutex
		(void) _pNC->hasObserver(obs);
		(void) _pNC->hasObservers();
		std::size_t count = _pNC->countObservers();
		(void)count;
		int backlog = _pNC->backlog();
		(void)backlog;

		// Every 3rd call, remove an observer from within the handler
		// This tests the write path: handler holds Observer mutex,
		// removeObserver needs NC mutex then calls disable which needs Observer mutex again
		if (callCount % 3 == 0)
		{
			_pNC->removeObserver(obs);
		}
	}

	Poco::Thread::sleep(50);
}


void NotificationCenterTest::testDeadlock()
{
	// Test 1: Verify correct behavior without concurrency
	{
		NotificationCenter nc;
		NObserver<NotificationCenterTest, Notification> obs(*this, &NotificationCenterTest::handleAuto);

		// Verify initial state
		assertTrue(!nc.hasObservers());
		assertTrue(nc.countObservers() == 0);
		assertTrue(!nc.hasObserver(obs));

		// Add observer
		nc.addObserver(obs);

		// Verify observer was added
		assertTrue(nc.hasObservers());
		assertTrue(nc.countObservers() == 1);
		assertTrue(nc.hasObserver(obs));

		// Remove observer
		nc.removeObserver(obs);

		// Verify observer was removed
		assertTrue(!nc.hasObservers());
		assertTrue(nc.countObservers() == 0);
		assertTrue(!nc.hasObserver(obs));

		// Add multiple observers
		NObserver<NotificationCenterTest, Notification> obs2(*this, &NotificationCenterTest::handleAuto);
		NObserver<NotificationCenterTest, Notification> obs3(*this, &NotificationCenterTest::handleAuto);
		nc.addObserver(obs);
		nc.addObserver(obs2);
		nc.addObserver(obs3);

		assertTrue(nc.countObservers() == 3);

		// Clear all observers
		nc.clear();

		assertTrue(!nc.hasObservers());
		assertTrue(nc.countObservers() == 0);
	}

	// Test 2: Concurrent access to test for deadlocks
	static NotificationCenter nc;
	nc.clear(); // Ensure clean state for each test run
	_pNC = &nc;
	_handlerStarted = false;

	// Create multiple observers to exercise addObserver/removeObserver
	NObserver<NotificationCenterTest, Notification> obs1(*this, &NotificationCenterTest::handleDeadlock);
	NObserver<NotificationCenterTest, Notification> obs2(*this, &NotificationCenterTest::handleDeadlock);
	NObserver<NotificationCenterTest, Notification> obs3(*this, &NotificationCenterTest::handleDeadlock);

	std::atomic<bool> stop(false);
	std::atomic<int> notificationCount(0);
	std::atomic<int> addCount(0);
	std::atomic<int> removeCount(0);
	std::atomic<bool> clearFailed(false);
	std::atomic<bool> modifyDone(false);

	// Add initial observers
	nc.addObserver(obs1);
	nc.addObserver(obs2);
	nc.addObserver(obs3);

	// Verify initial state
	assertTrue(nc.countObservers() == 3);

	NotifyRunnable notifyRunnable(nc, stop, notificationCount);
	ModifyRunnable modifyRunnable(nc, *this, _handlerStarted, stop, addCount, removeCount, modifyDone);
	ClearRunnable clearRunnable(nc, _handlerStarted, stop, clearFailed, modifyDone);

	Poco::Thread notifyThread;
	Poco::Thread modifyThread;
	Poco::Thread clearThread;

	notifyThread.start(notifyRunnable);
	modifyThread.start(modifyRunnable);
	clearThread.start(clearRunnable);

	// Wait for ModifyRunnable and ClearRunnable to complete with timeout
	// NotifyRunnable runs continuously until we set stop flag
	auto startTime = std::chrono::steady_clock::now();
	const auto timeout = std::chrono::seconds(10);

	bool timedOut = false;
	while (modifyThread.isRunning() || clearThread.isRunning())
	{
		Poco::Thread::sleep(100);
		auto elapsed = std::chrono::steady_clock::now() - startTime;
		if (elapsed > timeout)
		{
			// Deadlock detected - test fails
			timedOut = true;
			break;
		}
	}

	// Stop the notification thread
	stop = true;

	// Wait a bit for notifyThread to see the stop flag
	Poco::Thread::sleep(500);

	if (timedOut)
	{
		fail("Deadlock detected: threads did not complete within timeout");
		return;
	}

	notifyThread.join();
	modifyThread.join();
	clearThread.join();

	// Verify operations completed successfully
	assertTrue(notificationCount > 0); // At least some notifications were posted
	assertTrue(addCount == removeCount); // Every add was matched with a remove
	assertTrue(!clearFailed); // Clear operation verified successfully

	// If we got here, no deadlock occurred - test passes
	_pNC = nullptr;
}


void NotificationCenterTest::testObserverStartedBeforeAdded()
{
	NotificationCenter nc;
	std::optional<bool> hasObservers;
	nc.addObserver(StartObserver(nc, hasObservers, false));
	assertTrue (hasObservers.has_value());
	assertFalse (*hasObservers);
	assertTrue (nc.countObservers() == 1);

	assertTrue (throws<Poco::IllegalStateException>([&] { nc.addObserver(StartObserver(nc, hasObservers, true)); }));
	assertTrue (nc.countObservers() == 1);
}


void NotificationCenterTest::testAsyncObserverDisableWhileNotified()
{
	const auto pNotified = std::make_shared<NotifiedObserver>();
	AutoPtr<TestNotification> pNf = new TestNotification;
	pNotified->observer.start();
	pNotified->observer.notify(pNf);
	assertTrue (pNotified->target.called.tryWait(5000));

	// Shares the observer: a call that does not return keeps what it uses.
	std::thread([pNotified]
	{
		pNotified->observer.disable();
		pNotified->disabled.set();
	}).detach();
	const bool disabled = pNotified->disabled.tryWait(5000);
	pNotified->target.stop = true;
	assertTrue (disabled);
}


void NotificationCenterTest::testAsyncObserverDisableHandlesQueued()
{
	static constexpr int COUNT {10000};
	GatedTarget target;
	AsyncObserver<GatedTarget, TestNotification> observer(target, &GatedTarget::handle);
	AutoPtr<TestNotification> pNf = new TestNotification;
	observer.start();
	for (int i = 0; i < COUNT; ++i) observer.notify(pNf);

	target.gate.set();
	observer.disable();

	assertEqual (COUNT, target.calls.load());
}


void NotificationCenterTest::setUp()
{
	_set.clear();
	_handle1Done = false;
	_handleAuto1Done = false;
	_handlerStarted = false;
	_handlerCallCount = 0;
	_pNC = nullptr;
}


void NotificationCenterTest::tearDown()
{
}


CppUnit::Test* NotificationCenterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("NotificationCenterTest");

	CppUnit_addTest(pSuite, NotificationCenterTest, testNotificationCenter1);
	CppUnit_addTest(pSuite, NotificationCenterTest, testNotificationCenter3);
	CppUnit_addTest(pSuite, NotificationCenterTest, testNotificationCenter4);
	CppUnit_addTest(pSuite, NotificationCenterTest, testNotificationCenter5);
	CppUnit_addTest(pSuite, NotificationCenterTest, testNotificationCenterAuto);
	CppUnit_addTest(pSuite, NotificationCenterTest, testMatcherChecksType);
	CppUnit_addTest(pSuite, NotificationCenterTest, testDefaultNotificationCenter);
	CppUnit_addTest(pSuite, NotificationCenterTest, testDeadlock);
	CppUnit_addTest(pSuite, NotificationCenterTest, testObserverStartedBeforeAdded);
	CppUnit_addTest(pSuite, NotificationCenterTest, testAsyncObserverDisableWhileNotified);
	CppUnit_addTest(pSuite, NotificationCenterTest, testAsyncObserverDisableHandlesQueued);

	return pSuite;
}
