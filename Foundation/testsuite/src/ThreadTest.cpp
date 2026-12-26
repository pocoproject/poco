//
// ThreadTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ThreadTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/ThreadTarget.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/SharedPtr.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#if defined(__sun) && defined(__SVR4) && !defined(__EXTENSIONS__)
#define __EXTENSIONS__
#endif
#include <climits>
#include <iostream>
#include <memory>
#include <utility>


using Poco::Thread;
using Poco::Runnable;
using Poco::ThreadTarget;
using Poco::Event;


class MyRunnable: public Runnable
{
public:
	MyRunnable() = default;

	void run() override
	{
		Thread* pThread = Thread::current();
		if (pThread != nullptr)
		{
			_threadName = pThread->name();
#ifndef POCO_NO_THREADNAME
			auto *pThreadImpl = reinterpret_cast<Poco::ThreadImpl *>(pThread);
			_osThreadName = pThreadImpl->getOSThreadNameImpl();
#endif
		}
		_ran = true;
		_event.wait();
	}

	bool ran() const
	{
		return _ran;
	}

	const std::string& threadName() const
	{
		return _threadName;
	}

#ifndef POCO_NO_THREADNAME
	const std::string& osThreadName() const
	{
		return _osThreadName;
	}
#endif

	void notify()
	{
		_event.set();
	}

	static void staticFunc()
	{
		++_staticVar;
	}

	static int _staticVar;

private:
	bool _ran = false;
	std::string _threadName;
#ifndef POCO_NO_THREADNAME
	std::string _osThreadName;
#endif
	Event _event;
};


int MyRunnable::_staticVar = 0;


void freeFunc()
{
	++MyRunnable::_staticVar;
}


void freeFunc(void* pData)
{
	MyRunnable::_staticVar += *reinterpret_cast<int*>(pData);
}


class NonJoinRunnable : public Runnable
{
public:
	NonJoinRunnable() : _finished(false)
	{
	}

	void run() override
	{
		_finished = true;
	}

	bool finished() const
	{
		return _finished;
	}

private:
	std::atomic<bool> _finished;
};


class JoinRunnable : public Runnable
{
public:
	JoinRunnable() : _stop(false), _running(false)
	{
	}

	void run() override
	{
		_running = true;
		while (!_stop)
			Thread::sleep(100);
		_running = false;
	}

	void stop()
	{
		_stop = true;
	}

	bool running() const
	{
		return _running;
	}

private:
	std::atomic<bool> _stop;
	std::atomic<bool> _running;
};


class TrySleepRunnable : public Runnable
{
public:
	TrySleepRunnable() : _counter(0), _sleepy(true)
	{
	}

	void run() override
	{
		_sleepy = !Thread::trySleep(300000);
		++_counter;
		_sleepy = !Thread::trySleep(300000);
		++_counter;
		_sleepy = !Thread::trySleep(100);
		++_counter;
	}

	int counter() const
	{
		return _counter;
	}

	bool isSleepy() const
	{
		return _sleepy;
	}

private:
	std::atomic<int> _counter;
	std::atomic<bool> _sleepy;
};


class InterruptionRunnable : public Runnable
{
public:
	void run() override
	{
		_sleep = !Thread::trySleep(300000);
		_interrupted = Thread::current()->isInterrupted();

		try
		{
			Thread::current()->checkInterrupted();
		}
		catch (const Poco::ThreadInterruptedException&)
		{
			_exception = true;
		}

		// interrupt state should be cleared
		if (!Thread::current()->isInterrupted())
		{
			_interruptCleared = true;
		}

		// interrupt state should be cleared
		try
		{
			Thread::current()->checkInterrupted();
			_exceptionCleared = true;
		}
		catch (const Poco::ThreadInterruptedException&)
		{
			_exceptionCleared = false;
		}
	}

	bool isTestOK() const
	{
		if (_sleep &&
			_interrupted &&
			_exception &&
			_interruptCleared &&
			_exceptionCleared)
		{
			return true;
		}
		return false;
	}

private:
	bool _sleep = false;
	bool _interrupted = false;
	bool _exception = false;
	bool _interruptCleared = false;
	bool _exceptionCleared = false;
};


ThreadTest::ThreadTest(const std::string& name): CppUnit::TestCase(name)
{
}


ThreadTest::~ThreadTest() = default;


void ThreadTest::testThread()
{
	Thread thread;
	MyRunnable r;
	assertTrue (!thread.isRunning());
	thread.start(r);
	Thread::sleep(200);
	assertTrue (thread.isRunning());
	r.notify();
	thread.join();
	assertTrue (!thread.isRunning());
	assertTrue (r.ran());
	assertTrue (!r.threadName().empty());
#ifndef POCO_NO_THREADNAME
	assertTrue (!r.osThreadName().empty());
#endif
}


void ThreadTest::testNamedThread()
{
	Thread thread("MyThread");
	MyRunnable r;
	thread.start(r);
	r.notify();
	thread.join();
	assertTrue (r.ran());
	assertTrue (r.threadName() == "MyThread");
#ifndef POCO_NO_THREADNAME
	assertTrue (r.osThreadName() == r.threadName());
#endif

	// name len > POCO_MAX_THREAD_NAME_LEN
	Thread thread2("0123456789aaaaaaaaaa9876543210");
	MyRunnable r2;
	thread2.start(r2);
	r2.notify();
	thread2.join();
	assertTrue (r2.ran());
#ifndef POCO_NO_THREADNAME
	assertTrue (r2.osThreadName() == r2.threadName());
#endif
	assertTrue (r2.threadName().length() <= POCO_MAX_THREAD_NAME_LEN);
	assertTrue (std::string(r2.threadName(), 0, 7) == "0123456");
	assertTrue (std::string(r2.threadName(), r2.threadName().size() - 7) == "6543210");
}


void ThreadTest::testCurrent()
{
	assertNullPtr (Thread::current());
}


void ThreadTest::testThreads()
{
	Thread thread1("Thread1");
	Thread thread2("Thread2");
	Thread thread3("Thread3");
	Thread thread4("Thread4");

	MyRunnable r1;
	MyRunnable r2;
	MyRunnable r3;
	MyRunnable r4;
	assertTrue (!thread1.isRunning());
	assertTrue (!thread2.isRunning());
	assertTrue (!thread3.isRunning());
	assertTrue (!thread4.isRunning());
	thread1.start(r1);
	Thread::sleep(200);
	assertTrue (thread1.isRunning());
	assertTrue (!thread2.isRunning());
	assertTrue (!thread3.isRunning());
	assertTrue (!thread4.isRunning());
	thread2.start(r2);
	thread3.start(r3);
	thread4.start(r4);
	Thread::sleep(200);
	assertTrue (thread1.isRunning());
	assertTrue (thread2.isRunning());
	assertTrue (thread3.isRunning());
	assertTrue (thread4.isRunning());
	r4.notify();
	thread4.join();
	assertTrue (!thread4.isRunning());
	assertTrue (thread1.isRunning());
	assertTrue (thread2.isRunning());
	assertTrue (thread3.isRunning());
	r3.notify();
	thread3.join();
	assertTrue (!thread3.isRunning());
	r2.notify();
	thread2.join();
	assertTrue (!thread2.isRunning());
	r1.notify();
	thread1.join();
	assertTrue (!thread1.isRunning());
	assertTrue (r1.ran());
	assertTrue (r1.threadName() == "Thread1");
	assertTrue (r2.ran());
	assertTrue (r2.threadName() == "Thread2");
	assertTrue (r3.ran());
	assertTrue (r3.threadName() == "Thread3");
	assertTrue (r4.ran());
	assertTrue (r4.threadName() == "Thread4");
}


void ThreadTest::testTryJoin()
{
	Thread thread;
	MyRunnable r;
	assertTrue (!thread.isRunning());
	thread.start(r);
	Thread::sleep(200);
	assertTrue (thread.isRunning());
	assertTrue (!thread.tryJoin(100));
	r.notify();
	assertTrue (thread.tryJoin(500));
	assertTrue (thread.tryJoin(500));
	assertTrue (!thread.isRunning());
}


void ThreadTest::testJoin()
{
	Thread thread;
	JoinRunnable r;
	assertTrue(!thread.isRunning());
	thread.start(r);
	Thread::sleep(200);
	assertTrue(thread.isRunning());
	assertTrue(!thread.tryJoin(100));
	r.stop();
	thread.join();
	assertTrue(thread.tryJoin(100));
	assertTrue(!thread.isRunning());
	assertTrue(!r.running());
}


void ThreadTest::testNotJoin()
{
	Thread thread;
	NonJoinRunnable r;
	thread.start(r);

	while (!r.finished())
	{
		Thread::sleep(10);
	}

	Thread::sleep(100);
	assertTrue (!thread.isRunning());
}


void ThreadTest::testTrySleep()
{
	Thread thread;
	TrySleepRunnable r;
	assertTrue (r.isSleepy());
	assertTrue (!thread.isRunning());
	assertTrue (r.counter() == 0);
	thread.start(r);
	auto waitForCounter = [&](int expected)
	{
		for (int i = 0; i < 500 && r.counter() < expected; ++i)
			Thread::sleep(10);
	};
	auto waitNotRunning = [&]()
	{
		// run() returns immediately after the third counter increment,
		// but Thread's internal state machine takes a few cycles to
		// catch up; on Windows static-mt the gap is observable. Poll
		// up to 5 s before reporting the thread as still running.
		for (int i = 0; i < 500 && thread.isRunning(); ++i)
			Thread::sleep(10);
	};
	try
	{
		assertTrue (thread.isRunning());
		assertTrue (r.counter() == 0);
		assertTrue (r.isSleepy());
		Thread::sleep(100);
		assertTrue (r.counter() == 0);
		assertTrue (r.isSleepy());
		thread.wakeUp();
		waitForCounter(1);
		assertTrue (r.counter() == 1);
		assertTrue (r.isSleepy());
		Thread::sleep(100);
		assertTrue (r.counter() == 1);
		thread.wakeUp();
		waitForCounter(2);
		assertTrue (r.counter() == 2);
		assertTrue (r.isSleepy());
		waitForCounter(3);
		assertTrue (r.counter() == 3);
		assertTrue (!r.isSleepy());
		waitNotRunning();
		assertTrue (!thread.isRunning());
	}
	catch (...)
	{
		thread.wakeUp();
		thread.join();
		throw;
	}
	thread.wakeUp();
	assertTrue (thread.tryJoin(5000));
	assertTrue (!thread.isRunning());
}


void ThreadTest::testNotRun()
{
	Thread thread;
}


void ThreadTest::testNotRunJoin()
{
	Thread thread;
	thread.join();
}


void ThreadTest::testThreadTarget()
{
	ThreadTarget te(&MyRunnable::staticFunc);
	Thread thread;

	assertTrue (!thread.isRunning());

	int tmp = MyRunnable::_staticVar;
	thread.start(te);
	thread.join();
	assertTrue (tmp + 1 == MyRunnable::_staticVar);

	ThreadTarget te1(freeFunc);
	assertTrue (!thread.isRunning());

	tmp = MyRunnable::_staticVar;
	thread.start(te1);
	thread.join();
	assertTrue (tmp + 1 == MyRunnable::_staticVar);
}


void ThreadTest::testThreadFunction()
{
	Thread thread;

	assertTrue (!thread.isRunning());

	MyRunnable::_staticVar = 0;
	int tmp = 1;
	thread.start(freeFunc, &tmp);
	thread.join();
	assertTrue (tmp == MyRunnable::_staticVar);

	assertTrue (!thread.isRunning());

	tmp = MyRunnable::_staticVar = 0;
	thread.start(freeFunc, &tmp);
	thread.join();
	assertTrue (0 == MyRunnable::_staticVar);
}


struct Functor
{
	void operator () ()
	{
		++MyRunnable::_staticVar;
	}
};


void ThreadTest::testThreadFunctor()
{
	Thread thread;

	assertTrue (!thread.isRunning());

	MyRunnable::_staticVar = 0;
	thread.startFunc(Functor());
	thread.join();
	assertTrue (1 == MyRunnable::_staticVar);

	assertTrue (!thread.isRunning());

	Thread thread2;

	assertTrue (!thread2.isRunning());

	MyRunnable::_staticVar = 0;
	thread.startFunc([] ()
	{
		MyRunnable::_staticVar++;
	});
	thread.join();
	assertTrue (1 == MyRunnable::_staticVar);

	assertTrue (!thread2.isRunning());
}


struct CountingFunctor
{
	void operator () ()
	{
		++calls;
		++*pTotalCalls;
	}

	int calls = 0;
	std::shared_ptr<int> pTotalCalls = std::make_shared<int>(0); // shared with the copies
};


void ThreadTest::testStartFuncCopiesLvalue()
{
	Thread thread;

	CountingFunctor functor;
	thread.startFunc(functor);
	thread.join();
	assertEqual (0, functor.calls);
	assertTrue (functor.pTotalCalls != nullptr);
	assertEqual (1, *functor.pTotalCalls);

	const CountingFunctor constFunctor;
	thread.startFunc(constFunctor);
	thread.join();
	assertEqual (1, *constFunctor.pTotalCalls);
}


void ThreadTest::testStartFuncMovesRvalue()
{
	int result = 0;
	auto moveOnly = [pValue = std::make_unique<int>(42), &result]() { result = *pValue; };

	Thread thread;
	thread.startFunc(std::move(moveOnly));
	thread.join();
	assertEqual (42, result);
}


void ThreadTest::testThreadStackSize()
{
	int stackSize = 50000000;

	Thread thread;

	assertTrue (0 == thread.getStackSize());
	thread.setStackSize(stackSize);
	assertTrue (stackSize <= thread.getStackSize());
	MyRunnable::_staticVar = 0;
	int tmp = 1;
	thread.start(freeFunc, &tmp);
	thread.join();
	assertTrue (1 == MyRunnable::_staticVar);

	stackSize = 1;
	thread.setStackSize(stackSize);

#if defined(POCO_OS_FAMILY_BSD) // on BSD family, stack size is rounded
	#ifdef PTHREAD_STACK_MIN
		assertTrue (PTHREAD_STACK_MIN == thread.getStackSize());
	#else
		assertTrue (stackSize >= thread.getStackSize());
	#endif
#endif

// disabled on FreeBSD; segfaults due to stack overflow,
// possibly happens on other BSD OSes)
#if (POCO_OS == POCO_OS_FREE_BSD)
	{
		int tmp = MyRunnable::_staticVar;
		thread.start(freeFunc, &tmp);
		thread.join();
		assertTrue (tmp * 2 == MyRunnable::_staticVar);
		thread.setStackSize(0);
		assertTrue (0 == thread.getStackSize());
		tmp = MyRunnable::_staticVar;
		thread.start(freeFunc, &tmp);
		thread.join();
		assertTrue (tmp * 2 == MyRunnable::_staticVar);
	}
#endif
}


void ThreadTest::testSleep()
{
	Poco::Timestamp start;
	Thread::sleep(200);
	Poco::Timespan elapsed = start.elapsed();
	assertTrue (elapsed.totalMilliseconds() >= 190 && elapsed.totalMilliseconds() < 250);
}


void ThreadTest::testAffinity()
{
#if POCO_OS == POCO_OS_LINUX
	MyRunnable mr;
	Thread t;
	t.start(mr);
	assertTrue (t.setAffinity(0));
	assertEqual (t.getAffinity(), 0);
	mr.notify();
	t.join();
#else
	std::cout << "not implemented";
#endif
}


void ThreadTest::testInterrupt()
{
	Thread thread;

	for (int i = 0; i < 2; i++)
	{
		InterruptionRunnable r;

		thread.start(r);
		Thread::sleep(200);
		assertTrue (thread.isRunning());
		assertTrue (!thread.tryJoin(100));

		// interrupt
		thread.interrupt();
		thread.join();

		// clear the interrupt state to re-use the thread
		thread.clearInterrupt();
		assertTrue (!thread.isInterrupted());

		try
		{
			thread.checkInterrupted();
		}
		catch (const std::exception&)
		{
			assertTrue (false);
		}

		assertTrue (r.isTestOK());
	}
}


void ThreadTest::testStartFailureLeavesNoThread()
{
	Thread thread;
#if defined(POCO_OS_FAMILY_WINDOWS)
	// Not a THREAD_PRIORITY_* value, so SetThreadPriority() fails.
	constexpr int NO_SUCH_PRIORITY = 100;
	thread.setOSPriority(NO_SUCH_PRIORITY);
#else
	// No scheduling policy has this value, so pthread_setschedparam() fails.
	constexpr int NO_SUCH_POLICY = 999;
	thread.setOSPriority(0, NO_SUCH_POLICY);
#endif

	std::atomic<bool> ran(false);
	try
	{
		thread.startFunc([&ran]() { ran = true; });
		fail("start must fail");
	}
	catch (const Poco::SystemException&)
	{
	}
	assertTrue (!thread.isRunning());
	thread.join();
	assertTrue (!ran);

	thread.setPriority(Thread::PRIO_LOW);
	thread.startFunc([&ran]() { ran = true; });
	thread.join();
	assertTrue (ran);
}


void ThreadTest::testStartWithPriority()
{
	Thread thread;
	std::atomic<bool> ran(false);
	thread.setPriority(Thread::PRIO_LOW);
	thread.startFunc([&ran]() { ran = true; });
	thread.join();
	assertTrue (ran);
	assertTrue (!thread.isRunning());
}


void ThreadTest::testStartNullTarget()
{
	Thread thread;
	try
	{
		thread.start(Poco::SharedPtr<Poco::Runnable>());
		fail("start must fail");
	}
	catch (const Poco::NullPointerException&)
	{
	}
	assertTrue (!thread.isRunning());
}


void ThreadTest::testSetPriorityFailureKeepsPriority()
{
	// Not a Thread::Priority value, but within the range of the enumeration: on a running thread,
	// mapPrio() rejects it (POSIX) and SetThreadPriority() fails (Windows).
	constexpr auto NO_SUCH_PRIORITY = static_cast<Thread::Priority>(static_cast<int>(Thread::PRIO_HIGHEST) + 1);

	Thread thread;
	Event go;
	thread.startFunc([&go]() { go.wait(); });
	bool failed = false;
	try
	{
		thread.setPriority(NO_SUCH_PRIORITY);
	}
	catch (const Poco::Exception&)
	{
		failed = true;
	}
	const Thread::Priority prioAfterFailure = thread.getPriority();
	thread.setPriority(Thread::PRIO_LOW);
	const Thread::Priority prioAfterSuccess = thread.getPriority();
	go.set();
	thread.join();

	assertTrue (failed);
	assertTrue (prioAfterFailure == Thread::PRIO_NORMAL);
	assertTrue (prioAfterSuccess == Thread::PRIO_LOW);
}


void ThreadTest::setUp()
{
}


void ThreadTest::tearDown()
{
}


CppUnit::Test* ThreadTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ThreadTest");

	CppUnit_addTest(pSuite, ThreadTest, testThread);
	CppUnit_addTest(pSuite, ThreadTest, testNamedThread);
	CppUnit_addTest(pSuite, ThreadTest, testCurrent);
	CppUnit_addTest(pSuite, ThreadTest, testThreads);
	CppUnit_addTest(pSuite, ThreadTest, testTryJoin);
	CppUnit_addTest(pSuite, ThreadTest, testJoin);
	CppUnit_addTest(pSuite, ThreadTest, testNotJoin);
	CppUnit_addTest(pSuite, ThreadTest, testNotRun);
	CppUnit_addTest(pSuite, ThreadTest, testNotRunJoin);
	CppUnit_addTest(pSuite, ThreadTest, testTrySleep);
	CppUnit_addTest(pSuite, ThreadTest, testThreadTarget);
	CppUnit_addTest(pSuite, ThreadTest, testThreadFunction);
	CppUnit_addTest(pSuite, ThreadTest, testThreadFunctor);
	CppUnit_addTest(pSuite, ThreadTest, testStartFuncCopiesLvalue);
	CppUnit_addTest(pSuite, ThreadTest, testStartFuncMovesRvalue);
	CppUnit_addTest(pSuite, ThreadTest, testThreadStackSize);
	CppUnit_addTest(pSuite, ThreadTest, testSleep);
	CppUnit_addTest(pSuite, ThreadTest, testAffinity);
	CppUnit_addTest(pSuite, ThreadTest, testInterrupt);
	CppUnit_addTest(pSuite, ThreadTest, testStartFailureLeavesNoThread);
	CppUnit_addTest(pSuite, ThreadTest, testStartWithPriority);
	CppUnit_addTest(pSuite, ThreadTest, testStartNullTarget);
	CppUnit_addTest(pSuite, ThreadTest, testSetPriorityFailureKeepsPriority);

	return pSuite;
}
