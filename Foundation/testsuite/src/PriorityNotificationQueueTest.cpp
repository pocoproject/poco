//
// PriorityNotificationQueueTest.cpp
//
// Copyright (c) 2009, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "PriorityNotificationQueueTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "ReleaseProbe.h"
#include "Poco/PriorityNotificationQueue.h"
#include "Poco/Notification.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/RunnableAdapter.h"
#include "Poco/Random.h"
#include <array>
#include <atomic>


using Poco::PriorityNotificationQueue;
using Poco::Notification;
using Poco::Thread;
using Poco::RunnableAdapter;
using CppUnit::waitForCondition;


namespace
{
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
}


PriorityNotificationQueueTest::PriorityNotificationQueueTest(const std::string& name): CppUnit::TestCase(name)
{
}


PriorityNotificationQueueTest::~PriorityNotificationQueueTest() = default;


void PriorityNotificationQueueTest::testQueueDequeue()
{
	PriorityNotificationQueue queue;
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);
	Notification* pNf = queue.dequeueNotification();
	assertNullPtr(pNf);
	queue.enqueueNotification(new Notification, 1);
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 1);
	pNf = queue.dequeueNotification();
	assertNotNullPtr(pNf);
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);
	pNf->release();

	queue.enqueueNotification(new QTestNotification("first"), 1);
	queue.enqueueNotification(new QTestNotification("fourth"), 4);
	queue.enqueueNotification(new QTestNotification("third"), 3);
	queue.enqueueNotification(new QTestNotification("second"), 2);
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 4);
	QTestNotification* pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "first");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 3);
	pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "second");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 2);
	pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "third");
	pTNf->release();
	assertTrue (!queue.empty());
	assertTrue (queue.size() == 1);
	pTNf = dynamic_cast<QTestNotification*>(queue.dequeueNotification());
	assertNotNullPtr(pTNf);
	assertTrue (pTNf->data() == "fourth");
	pTNf->release();
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);

	pNf = queue.dequeueNotification();
	assertNullPtr(pNf);
}


void PriorityNotificationQueueTest::testWaitDequeue()
{
	PriorityNotificationQueue queue;
	queue.enqueueNotification(new QTestNotification("third"), 3);
	queue.enqueueNotification(new QTestNotification("fourth"), 4);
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


void PriorityNotificationQueueTest::testThreads()
{
	// The workers sleep up to 4 ms after each notification. Windows rounds each
	// sleep up to its timer tick of about 15.6 ms, so the count is kept small
	// enough for the queue to drain well within the wait below.
	const int NOTIFICATION_COUNT = 500;

	Thread t1("thread1");
	Thread t2("thread2");
	Thread t3("thread3");

	RunnableAdapter<PriorityNotificationQueueTest> ra(*this, &PriorityNotificationQueueTest::work);
	t1.start(ra);
	t2.start(ra);
	t3.start(ra);
	for (int i = 0; i < NOTIFICATION_COUNT; ++i)
	{
		_queue.enqueueNotification(new Notification, 1);
	}
	// Wait for queue to drain, but always cleanup threads before asserting
	// to avoid detached threads accessing destroyed Thread objects
	bool queueEmptied = waitForCondition([&]{ return _queue.empty(); }, 20000);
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


void PriorityNotificationQueueTest::testDefaultQueue()
{
	PriorityNotificationQueue& queue = PriorityNotificationQueue::defaultQueue();
	assertTrue (queue.empty());
	assertTrue (queue.size() == 0);
}


void PriorityNotificationQueueTest::testWakeUpAllBeforeWait()
{
	constexpr int NUM_THREADS = 3;
	constexpr long JOIN_TIMEOUT = 5000;
	PriorityNotificationQueue queue;
	queue.wakeUpAll();

	// The threads start to wait only after wakeUpAll().
	std::atomic<int> returnedNull(0);
	std::array<Thread, NUM_THREADS> threads;
	for (auto& thread: threads)
	{
		thread.startFunc([&queue, &returnedNull]()
		{
			Notification::Ptr pNf = queue.waitDequeueNotification();
			if (pNf.isNull()) ++returnedNull;
		});
	}
	bool allJoined = true;
	for (auto& thread: threads)
	{
		if (!thread.tryJoin(JOIN_TIMEOUT)) allJoined = false;
	}
	if (!allJoined)
	{
		// Releases the waiting threads before the Thread objects are destroyed.
		queue.wakeUpAll();
		for (auto& thread: threads) thread.join();
	}
	assertTrue (allJoined);
	assertTrue (returnedNull == NUM_THREADS);

	// After an enqueue, a thread waits again until it gets a notification.
	queue.enqueueNotification(new QTestNotification("first"), 1);
	Notification::Ptr pFirst = queue.dequeueNotification();
	assertTrue (!pFirst.isNull());
	std::string received;
	Thread waiter;
	waiter.startFunc([&queue, &received]()
	{
		Notification::Ptr pNf = queue.waitDequeueNotification();
		auto* pTNf = dynamic_cast<QTestNotification*>(pNf.get());
		if (pTNf != nullptr) received = pTNf->data();
	});
	const bool waited = waitForCondition([&queue]() { return queue.hasIdleThreads(); }, JOIN_TIMEOUT, 10);
	queue.enqueueNotification(new QTestNotification("second"), 1);
	assertTrue (waiter.tryJoin(JOIN_TIMEOUT));
	assertTrue (waited);
	assertTrue (received == "second");
}


void PriorityNotificationQueueTest::testClearReleasesOutsideLock()
{
	PriorityNotificationQueue queue;
	Poco::Thread thread;
	bool used = false;
	queue.enqueueNotification(new ReleaseProbe([&queue] { static_cast<void>(queue.size()); }, thread, used), 1);
	queue.clear();
	thread.join();
	assertTrue (used);
}


void PriorityNotificationQueueTest::setUp()
{
	_handled.clear();
}


void PriorityNotificationQueueTest::tearDown()
{
}


void PriorityNotificationQueueTest::work()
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


CppUnit::Test* PriorityNotificationQueueTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("PriorityNotificationQueueTest");

	CppUnit_addTest(pSuite, PriorityNotificationQueueTest, testQueueDequeue);
	CppUnit_addTest(pSuite, PriorityNotificationQueueTest, testWaitDequeue);
	CppUnit_addTest(pSuite, PriorityNotificationQueueTest, testThreads);
	CppUnit_addTest(pSuite, PriorityNotificationQueueTest, testDefaultQueue);
	CppUnit_addTest(pSuite, PriorityNotificationQueueTest, testWakeUpAllBeforeWait);
	CppUnit_addTest(pSuite, PriorityNotificationQueueTest, testClearReleasesOutsideLock);

	return pSuite;
}
