//
// ActivityTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ActivityTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Activity.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/ThreadPool.h"
#include <atomic>
#include <memory>
#include <stdexcept>
#include <thread>


using Poco::Activity;
using Poco::Clock;
using Poco::NoThreadAvailableException;
using Poco::Thread;
using Poco::ThreadPool;
using Poco::TimeoutException;
using CppUnit::waitForCondition;


namespace
{
	class ActiveObject
	{
	public:
		ActiveObject():
			_activity(this, &ActiveObject::run),
			_count(0)
		{
		}

		~ActiveObject() = default;

		Activity<ActiveObject>& activity()
		{
			return _activity;
		}

		Poco::UInt64 count() const
		{
			return _count.load();
		}

	protected:
		void run()
		{
			while (!_activity.isStopped())
				++_count;
		}

	private:
		Activity<ActiveObject>        _activity;
		std::atomic<Poco::UInt64>     _count;
	};

	class BriefActiveObject
	{
	public:
		BriefActiveObject():
			_activity(this, &BriefActiveObject::run),
			_count(0)
		{
		}

		~BriefActiveObject() = default;

		Activity<BriefActiveObject>& activity()
		{
			return _activity;
		}

		Poco::UInt64 count() const
		{
			return _count.load();
		}

	protected:
		void run()
		{
			while (!_activity.isStopped())
			{
				++_count;
				if (_count.load() > 2)
					break;
			}
		}

	private:
		Activity<BriefActiveObject>   _activity;
		std::atomic<Poco::UInt64>     _count;
	};


	class ThrowingActiveObject
	{
	public:
		[[noreturn]] void run();
	};


	void ThrowingActiveObject::run()
	{
		throw std::runtime_error("activity");
	}


	constexpr long WAIT_TIMEOUT_MS = 5000;
	constexpr Clock::ClockDiff MAX_TIME_US = 2000000; // ends the tests with many rounds early on a busy machine


	void spinWhileRunning(const Activity<BriefActiveObject>& activity)
		/// Returns as soon as the method has ended. waitForCondition() sleeps between its checks
		/// and would miss the moment in which the thread is about to leave the activity.
	{
		constexpr int SPINS = 100000;

		int spins = 0;
		while (activity.isRunning())
		{
			// the thread of the activity may need this processor
			if (spins < SPINS) ++spins;
			else Thread::yield();
		}
	}


	void keepWaiting(Activity<BriefActiveObject>& activity, const std::atomic<bool>& done)
		/// Calls wait() and wait(0) until done is set. This must not affect the runs. It delays the end of a run
		/// now and then, so that start() is called before the thread of the previous run has left the activity.
	{
		while (!done)
		{
			activity.wait();
			try
			{
				activity.wait(0);
			}
			catch (TimeoutException&)
			{
			}
			Thread::yield();
		}
	}
}


ActivityTest::ActivityTest(const std::string& name): CppUnit::TestCase(name)
{
}


ActivityTest::~ActivityTest() = default;


void ActivityTest::testActivity()
{
	ActiveObject activeObj;
	assertTrue (activeObj.activity().isStopped());
	activeObj.activity().start();
	assertTrue (!activeObj.activity().isStopped());
	assertTrue (waitForCondition([&]{ return activeObj.activity().isRunning(); }, 5000));
	// Wait for the activity to actually run at least once before stopping
	assertTrue (waitForCondition([&]{ return activeObj.count() > 0; }, 5000));
	activeObj.activity().stop();
	activeObj.activity().wait();
	assertTrue (activeObj.count() > 0);
}

void ActivityTest::testActivityFinishes()
{
	BriefActiveObject briefActiveObj;
	assertTrue (briefActiveObj.activity().isStopped());
	briefActiveObj.activity().start();
	assertTrue (!briefActiveObj.activity().isStopped());
	assertTrue (waitForCondition([&]{ return !briefActiveObj.activity().isRunning(); }, 5000));
	assertTrue (briefActiveObj.count() == 3);
}


void ActivityTest::testWaitBlocksOnlyDuringRun()
{
	ActiveObject activeObj;
	activeObj.activity().wait(WAIT_TIMEOUT_MS);

	activeObj.activity().start();
	try
	{
		activeObj.activity().wait(1);
		fail ("the activity is running - must throw");
	}
	catch (TimeoutException&)
	{
	}
	assertTrue (activeObj.activity().isRunning());

	activeObj.activity().stop();
	activeObj.activity().wait(WAIT_TIMEOUT_MS);
	assertTrue (!activeObj.activity().isRunning());
	activeObj.activity().wait(WAIT_TIMEOUT_MS);
	activeObj.activity().wait();
}


void ActivityTest::testStartWithoutThread()
{
	constexpr int STARTS = 1000;

	ThreadPool pool(1, 1);
	ActiveObject activeObj;
	activeObj.activity().start(pool);
	activeObj.activity().start(pool); // does nothing while the activity is running

	BriefActiveObject briefActiveObj;
	Activity<BriefActiveObject>& activity = briefActiveObj.activity();
	std::atomic<bool> done = false;
	bool timedOut = false;
	std::thread waiter([&]()
	{
		try
		{
			while (!done)
			{
				activity.wait(WAIT_TIMEOUT_MS);
				Thread::yield();
			}
		}
		catch (TimeoutException&)
		{
			timedOut = true;
		}
	});
	int failures = 0;
	for (int i = 0; i < STARTS; ++i)
	{
		try
		{
			activity.start(pool);
		}
		catch (NoThreadAvailableException&)
		{
			++failures;
		}
	}
	done = true;
	waiter.join();
	assertEqual (STARTS, failures);
	assertTrue (!timedOut);
	assertTrue (!activity.isRunning());

	activeObj.activity().stop();
	pool.joinAll();
	activity.start(pool);
	activity.wait(WAIT_TIMEOUT_MS);
	assertTrue (briefActiveObj.count() == 3);
}


void ActivityTest::testExceptionEndsRun()
{
	ThreadPool pool(1, 1);
	ThrowingActiveObject throwingObj;
	Activity<ThrowingActiveObject> activity(&throwingObj, &ThrowingActiveObject::run);
	activity.start(pool);
	activity.wait(WAIT_TIMEOUT_MS);
	assertTrue (!activity.isRunning());
}


void ActivityTest::testRestartAfterEnd()
{
	constexpr int ROUNDS = 8000;

	ThreadPool pool(2, 2);
	BriefActiveObject briefActiveObj;
	Activity<BriefActiveObject>& activity = briefActiveObj.activity();
	std::atomic<bool> done = false;
	std::thread waiter1([&]() { keepWaiting(activity, done); });
	std::thread waiter2([&]() { keepWaiting(activity, done); });

	int unfinished = 0;
	Poco::UInt64 count = 2; // the first run adds 3, each later run 1
	const Clock start;
	for (int i = 0; i < ROUNDS && !start.isElapsed(MAX_TIME_US); ++i)
	{
		activity.start(pool);
		spinWhileRunning(activity);
		if (briefActiveObj.count() != ++count) ++unfinished;
		activity.start(pool);
		activity.wait();
		if (briefActiveObj.count() != ++count || activity.isRunning()) ++unfinished;
		pool.joinAll();
	}
	done = true;
	waiter1.join();
	waiter2.join();
	assertEqual (0, unfinished);
}


void ActivityTest::testDestroyAfterEnd()
{
	constexpr int ROUNDS = 50000;

	// AddressSanitizer and ThreadSanitizer report a thread that still uses the destroyed activity
	ThreadPool pool(1, 1);
	const Clock start;
	for (int i = 0; i < ROUNDS && !start.isElapsed(MAX_TIME_US); ++i)
	{
		auto pBriefActiveObj = std::make_unique<BriefActiveObject>();
		pBriefActiveObj->activity().start(pool);
		// every fourth activity is destroyed at once, the others as soon as they no longer run
		if (i % 4 != 0) spinWhileRunning(pBriefActiveObj->activity());
		pBriefActiveObj.reset();
		pool.joinAll();
	}
}


void ActivityTest::setUp()
{
}


void ActivityTest::tearDown()
{
}


CppUnit::Test* ActivityTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ActivityTest");

	CppUnit_addTest(pSuite, ActivityTest, testActivity);
	CppUnit_addTest(pSuite, ActivityTest, testActivityFinishes);
	CppUnit_addTest(pSuite, ActivityTest, testWaitBlocksOnlyDuringRun);
	CppUnit_addTest(pSuite, ActivityTest, testStartWithoutThread);
	CppUnit_addTest(pSuite, ActivityTest, testExceptionEndsRun);
	CppUnit_addTest(pSuite, ActivityTest, testRestartAfterEnd);
	CppUnit_addTest(pSuite, ActivityTest, testDestroyAfterEnd);

	return pSuite;
}
