//
// NotificationQueueTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "NotificationQueueTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "ReleaseProbe.h"
#include "Poco/NotificationQueue.h"
#include "Poco/Notification.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/RunnableAdapter.h"
#include "Poco/Random.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>


using Poco::NotificationQueue;
using Poco::Notification;
using Poco::Thread;
using Poco::RunnableAdapter;


namespace
{
	constexpr std::chrono::seconds WAIT_LIMIT{10};


	class QTestNotification: public Notification
	{
	public:
		explicit QTestNotification(const std::string& data): _data(data)
		{
		}
		~QTestNotification() override = default;
		const std::string& data() const
		{
			return _data;
		}

	private:
		std::string _data;
	};


	[[nodiscard]] std::string dataOf(const Notification::Ptr& pNf)
		/// Returns the data of a QTestNotification, or an empty string
		/// for any other notification or nullptr.
	{
		const auto pTNf = pNf.cast<QTestNotification>();
		return pTNf != nullptr ? pTNf->data() : std::string();
	}
}


NotificationQueueTest::NotificationQueueTest(const std::string& name): CppUnit::TestCase(name)
{
}


NotificationQueueTest::~NotificationQueueTest() = default;


void NotificationQueueTest::testQueueDequeue()
{
	NotificationQueue queue;
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);
	Notification* pNf = queue.dequeueNotification();
	assertNullPtr(pNf);
	queue.enqueueNotification(new Notification);
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 1);
	pNf = queue.dequeueNotification();
	assertNotNullPtr(pNf);
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);
	pNf->release();

	queue.enqueueNotification(new QTestNotification("first"));
	queue.enqueueNotification(new QTestNotification("second"));
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 2);
	QTestNotification* pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "first");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 1);
	pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "second");
	pTNf->release();
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);

	pNf = queue.dequeueNotification();
	assertNullPtr(pNf);
}


void NotificationQueueTest::testQueueDequeueUrgent()
{
	NotificationQueue queue;
	queue.enqueueNotification(new QTestNotification("first"));
	queue.enqueueNotification(new QTestNotification("second"));
	queue.enqueueUrgentNotification(new QTestNotification("third"));
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 3);
	QTestNotification* pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "third");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 2);
	pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertTrue (pTNf->data() == "first");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 1);
	pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "second");
	pTNf->release();
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);

	Notification* pNf = queue.dequeueNotification();
	assertNullPtr(pNf);
}


void NotificationQueueTest::testWaitDequeue()
{
	NotificationQueue queue;
	queue.enqueueNotification(new QTestNotification("third"));
	queue.enqueueNotification(new QTestNotification("fourth"));
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 2);
	QTestNotification* pTNf = dynamic_cast<QTestNotification*>(queue.waitDequeueNotification(10));
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "third");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 1);
	pTNf = dynamic_cast<QTestNotification*>(queue.waitDequeueNotification(10));
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "fourth");
	pTNf->release();
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);

	Notification* pNf = queue.waitDequeueNotification(10);
	assertNullPtr(pNf);
}


void NotificationQueueTest::testThreads()
{
	// The workers sleep up to 4 ms after each notification. Windows rounds each
	// sleep up to its timer tick of about 15.6 ms, so the count is kept small
	// enough for the queue to drain well within the wait below.
	const int NOTIFICATION_COUNT = 500;

	Thread t1("thread1");
	Thread t2("thread2");
	Thread t3("thread3");

	RunnableAdapter<NotificationQueueTest> ra(*this, &NotificationQueueTest::work);
	t1.start(ra);
	t2.start(ra);
	t3.start(ra);
	for (int i = 0; i < NOTIFICATION_COUNT; ++i)
	{
		_queue.enqueueNotification(new Notification);
	}
	// Wait for queue to drain, but always cleanup threads before asserting
	// to avoid detached threads accessing destroyed Thread objects
	bool queueEmptied = false;
	for (int i = 0; i < 2000 && !queueEmptied; ++i)
	{
		queueEmptied = _queue.empty();
		if (!queueEmptied) Thread::sleep(10);
	}
	Thread::sleep(20);
	_queue.wakeUpAll();
	t1.join();
	t2.join();
	t3.join();
	assertTrue (queueEmptied);
	assertTrue (_handled.size() == NOTIFICATION_COUNT);
	assertTrue (_handled.contains("thread1"));
	assertTrue (_handled.contains("thread2"));
	assertTrue (_handled.contains("thread3"));
}


void NotificationQueueTest::testDefaultQueue()
{
	NotificationQueue& queue = NotificationQueue::defaultQueue();
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);
}


void NotificationQueueTest::setUp()
{
	_handled.clear();
}


void NotificationQueueTest::tearDown()
{
}


void NotificationQueueTest::work()
{
	Poco::Random rnd;
	Thread::sleep(50);
	Notification* pNf = _queue.waitDequeueNotification();
	while (pNf != nullptr)
	{
		pNf->release();
		_mutex.lock();
		_handled.insert(Thread::current()->name());
		_mutex.unlock();
		Thread::sleep(rnd.next(5));
		pNf = _queue.waitDequeueNotification();
	}
}


void NotificationQueueTest::testWakeUpAllBeforeWait()
{
	// Reproduce lost-wakeup race: wakeUpAll() is called when no thread is
	// in waitDequeueNotification() yet.  Without the fix, the thread that
	// subsequently enters the wait blocks forever.
	const int NUM_THREADS = 3;
	NotificationQueue queue;
	std::atomic<int> exited(0);

	// Call wakeUpAll() BEFORE any thread enters the wait.
	queue.wakeUpAll();

	// Now start threads that call waitDequeueNotification().
	// They must all return null immediately rather than blocking.
	auto worker = [&queue, &exited]()
	{
		Notification* pNf = queue.waitDequeueNotification();
		if (pNf == nullptr) ++exited;
	};

	std::vector<Thread*> threads;

	// Use raw threads to run the lambda via a simple Runnable wrapper
	struct LambdaRunnable : public Poco::Runnable
	{
		std::function<void()> fn;
		explicit LambdaRunnable(std::function<void()> f) : fn(std::move(f)) {}
		void run() override { fn(); }
	};

	std::vector<LambdaRunnable*> runnables;
	for (int i = 0; i < NUM_THREADS; ++i)
	{
		auto* r = new LambdaRunnable(worker);
		runnables.push_back(r);
		auto* t = new Thread;
		threads.push_back(t);
		t->start(*r);
	}

	// Wait for threads — with the fix they return immediately.
	// Without the fix this would hang, so use a generous timeout.
	bool allJoined = true;
	for (auto* t : threads)
	{
		if (!t->tryJoin(5000))
			allJoined = false;
	}
	if (!allJoined)
	{
		// Unblock any stuck threads before destroying Thread objects.
		queue.wakeUpAll();
		for (auto* t : threads) t->join();
	}
	for (auto* t : threads) delete t;
	for (auto* r : runnables) delete r;

	assertTrue(allJoined);
	assertTrue(exited == NUM_THREADS);

	// Part 2: verify queue is reusable after wakeUpAll().
	// Enqueuing a notification must reset _wokeUp so that
	// waitDequeueNotification() blocks and returns the notification
	// rather than returning nullptr.
	queue.enqueueNotification(new QTestNotification("after-wakeup"));

	Thread t;
	std::atomic<bool> gotNotification(false);
	std::string receivedData;
	auto reusableWorker = [&queue, &gotNotification, &receivedData]()
	{
		Notification* pNf = queue.waitDequeueNotification(5000);
		if (pNf != nullptr)
		{
			QTestNotification* pTNf = dynamic_cast<QTestNotification*>(pNf);
			if (pTNf != nullptr) receivedData = pTNf->data();
			pNf->release();
			gotNotification = true;
		}
	};

	LambdaRunnable reusableRun(reusableWorker);
	t.start(reusableRun);
	assertTrue(t.tryJoin(5000));
	assertTrue(gotNotification);
	assertTrue(receivedData == "after-wakeup");

	// Part 3: verify that a blocking wait (no notification queued)
	// works after the queue has been reused — i.e. _wokeUp is false
	// and waitDequeueNotification(timeout) times out normally.
	Thread t2;
	std::atomic<bool> timedOut(false);
	auto timeoutWorker = [&queue, &timedOut]()
	{
		Notification* pNf = queue.waitDequeueNotification(100);
		if (pNf == nullptr) timedOut = true;
	};
	LambdaRunnable timeoutRun(timeoutWorker);
	t2.start(timeoutRun);
	assertTrue(t2.tryJoin(5000));
	assertTrue(timedOut);
}


void NotificationQueueTest::testDequeueAllEmpty()
{
	NotificationQueue queue;
	assertTrue (queue.dequeueAll().empty());
	assertTrue (queue.empty());
}


void NotificationQueueTest::testDequeueAllOrder()
{
	NotificationQueue queue;
	queue.enqueueNotification(new QTestNotification("A"));
	queue.enqueueNotification(new QTestNotification("B"));
	queue.enqueueUrgentNotification(new QTestNotification("U"));

	const auto all = queue.dequeueAll();
	assertEqual (3, all.size());
	assertEqual ("U", dataOf(all[0]));
	assertEqual ("A", dataOf(all[1]));
	assertEqual ("B", dataOf(all[2]));
	assertTrue (queue.empty());
	assertTrue (queue.dequeueAll().empty());
}


void NotificationQueueTest::testDequeueAllKeepsWaitingThread()
{
	NotificationQueue queue;
	std::string received;
	Thread waiter;
	waiter.startFunc([&queue, &received]()
	{
		Notification::Ptr pNf = queue.waitDequeueNotification();
		received = dataOf(pNf);
	});

	const auto deadline = std::chrono::steady_clock::now() + WAIT_LIMIT;
	while (!queue.hasIdleThreads() && std::chrono::steady_clock::now() < deadline)
	{
		Thread::yield();
	}
	const bool waiting = queue.hasIdleThreads();
	const bool emptyResult = queue.dequeueAll().empty();
	// wakeUpAll() would have removed the thread from the wait queue.
	const bool stillWaiting = queue.hasIdleThreads();

	queue.enqueueNotification(new QTestNotification("after"));
	const bool joined = waiter.tryJoin(static_cast<long>(std::chrono::milliseconds(WAIT_LIMIT).count()));
	if (!joined)
	{
		queue.wakeUpAll();
		waiter.join();
	}

	assertTrue (waiting);
	assertTrue (emptyResult);
	assertTrue (stillWaiting);
	assertTrue (joined);
	assertEqual ("after", received);
}


void NotificationQueueTest::testDequeueAllConcurrentProducers()
{
	constexpr int PRODUCERS = 4;
	constexpr int PER_PRODUCER = 1000;
	constexpr std::size_t TOTAL = static_cast<std::size_t>(PRODUCERS) * PER_PRODUCER;
	NotificationQueue queue;

	std::vector<std::unique_ptr<Thread>> producers;
	for (int p = 0; p < PRODUCERS; ++p)
	{
		producers.push_back(std::make_unique<Thread>());
		producers.back()->startFunc([&queue, p]()
		{
			for (int i = 0; i < PER_PRODUCER; ++i)
			{
				queue.enqueueNotification(new QTestNotification(std::to_string(p) + ":" + std::to_string(i)));
			}
		});
	}

	std::size_t collected = 0;
	std::set<std::string> seen;
	const auto deadline = std::chrono::steady_clock::now() + WAIT_LIMIT;
	while (collected < TOTAL && std::chrono::steady_clock::now() < deadline)
	{
		const auto batch = queue.dequeueAll();
		if (batch.empty()) Thread::yield();
		for (const auto& pNf: batch)
		{
			seen.insert(dataOf(pNf));
		}
		collected += batch.size();
	}
	for (auto& pThread: producers)
	{
		pThread->join();
	}

	assertEqual (TOTAL, collected);
	assertEqual (TOTAL, seen.size());
	assertTrue (queue.empty());
}


void NotificationQueueTest::testClearReleasesOutsideLock()
{
	NotificationQueue queue;
	Poco::Thread thread;
	bool used = false;
	queue.enqueueNotification(new ReleaseProbe([&queue] { static_cast<void>(queue.size()); }, thread, used));
	queue.clear();
	thread.join();
	assertTrue (used);
}


CppUnit::Test* NotificationQueueTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("NotificationQueueTest");

	CppUnit_addTest(pSuite, NotificationQueueTest, testQueueDequeue);
	CppUnit_addTest(pSuite, NotificationQueueTest, testQueueDequeueUrgent);
	CppUnit_addTest(pSuite, NotificationQueueTest, testWaitDequeue);
	CppUnit_addTest(pSuite, NotificationQueueTest, testThreads);
	CppUnit_addTest(pSuite, NotificationQueueTest, testDefaultQueue);
	CppUnit_addTest(pSuite, NotificationQueueTest, testWakeUpAllBeforeWait);
	CppUnit_addTest(pSuite, NotificationQueueTest, testDequeueAllEmpty);
	CppUnit_addTest(pSuite, NotificationQueueTest, testDequeueAllOrder);
	CppUnit_addTest(pSuite, NotificationQueueTest, testDequeueAllKeepsWaitingThread);
	CppUnit_addTest(pSuite, NotificationQueueTest, testDequeueAllConcurrentProducers);
	CppUnit_addTest(pSuite, NotificationQueueTest, testClearReleasesOutsideLock);

	return pSuite;
}
