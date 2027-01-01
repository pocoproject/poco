//
// NamedMutexTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "NamedMutexTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/NamedMutex.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/Timestamp.h"
#if POCO_OS == POCO_OS_LINUX
#include <sys/wait.h>
#include <unistd.h>
#endif


using Poco::NamedMutex;
using Poco::Thread;
using Poco::Runnable;
using Poco::Timestamp;


static NamedMutex testMutex("TestMutex");


namespace
{
	class TestLock: public Runnable
	{
	public:
		void run() override
		{

			testMutex.lock();
			_timestamp.update();
			testMutex.unlock();
		}

		const Timestamp& timestamp() const
		{
			return _timestamp;
		}

	private:
		Timestamp _timestamp;
	};

	class TestTryLock: public Runnable
	{
	public:
		TestTryLock() = default;

		void run() override
		{
			if (testMutex.tryLock())
			{
				_locked = true;
				testMutex.unlock();
			}
		}

		bool locked() const
		{
			return _locked;
		}

	private:
		bool _locked = false;
	};
}


NamedMutexTest::NamedMutexTest(const std::string& name): CppUnit::TestCase(name)
{
}


NamedMutexTest::~NamedMutexTest() = default;


void NamedMutexTest::testLock()
{
	try
	{
		testMutex.lock();
		Thread thr;
		TestLock tl;
		thr.start(tl);
		Timestamp now;
		Thread::sleep(2000);
		testMutex.unlock();
		thr.join();
		assertTrue (tl.timestamp() > now);
	}
	catch(Poco::NotImplementedException& e)
	{
#if POCO_OS != POCO_OS_ANDROID
		throw e;
#endif
	}
}


void NamedMutexTest::testTryLock()
{
	Thread thr1;
	TestTryLock ttl1;
	thr1.start(ttl1);
	thr1.join();
#if POCO_OS != POCO_OS_ANDROID
	assertTrue (ttl1.locked());
#endif
	try
	{
		testMutex.lock();
		Thread thr2;
		TestTryLock ttl2;
		thr2.start(ttl2);
		thr2.join();
		testMutex.unlock();
		assertTrue (!ttl2.locked());
	}
	catch(Poco::NotImplementedException& e)
	{
#if POCO_OS != POCO_OS_ANDROID
		throw e;
#endif
	}
}


#if POCO_OS == POCO_OS_LINUX
void NamedMutexTest::testNamedMutexLifetime()
{
	int parentToChild[2];
	int childToParent[2];
	assertEqual (0, ::pipe(parentToChild));
	assertEqual (0, ::pipe(childToParent));

	const std::string name = "TestMutexLifetime";
	const pid_t child = ::fork();
	assertTrue (child >= 0);
	if (child == 0)
	{
		::close(parentToChild[1]);
		::close(childToParent[0]);

		char signal = 0;
		if (::read(parentToChild[0], &signal, sizeof(signal)) != sizeof(signal))
			::_exit(1);

		NamedMutex mutex(name);
		signal = 'R';
		if (::write(childToParent[1], &signal, sizeof(signal)) != sizeof(signal))
			::_exit(2);
		if (::read(parentToChild[0], &signal, sizeof(signal)) != sizeof(signal))
			::_exit(3);

		const bool locked = mutex.tryLock();
		if (locked) mutex.unlock();
		::_exit(locked ? 0 : 4);
	}

	::close(parentToChild[0]);
	::close(childToParent[1]);
	{
		NamedMutex owner(name);
		char signal = 'C';
		assertEqual (static_cast<ssize_t>(sizeof(signal)), ::write(parentToChild[1], &signal, sizeof(signal)));
		assertEqual (static_cast<ssize_t>(sizeof(signal)), ::read(childToParent[0], &signal, sizeof(signal)));
	}

	char signal = 'D';
	assertEqual (static_cast<ssize_t>(sizeof(signal)), ::write(parentToChild[1], &signal, sizeof(signal)));
	int status = 0;
	assertEqual (child, ::waitpid(child, &status, 0));
	assertTrue (WIFEXITED(status));
	assertEqual (0, WEXITSTATUS(status));
	::close(parentToChild[1]);
	::close(childToParent[0]);
}
#endif


void NamedMutexTest::setUp()
{
}


void NamedMutexTest::tearDown()
{
}


CppUnit::Test* NamedMutexTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("NamedMutexTest");

	CppUnit_addTest(pSuite, NamedMutexTest, testLock);
	CppUnit_addTest(pSuite, NamedMutexTest, testTryLock);
#if POCO_OS == POCO_OS_LINUX
	CppUnit_addTest(pSuite, NamedMutexTest, testNamedMutexLifetime);
#endif

	return pSuite;
}
