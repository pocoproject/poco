//
// TimerTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TimerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Thread.h"
#include "Poco/Stopwatch.h"


using Poco::Timer;
using Poco::TimerCallback;
using Poco::Thread;
using Poco::Stopwatch;


namespace
{
	// Well above the 100/200 ms intervals even under sanitizers, so a timer
	// that never fires fails the test instead of hanging the runner.
	const long WAIT_TIMEOUT_MS = 5000;
}


TimerTest::TimerTest(const std::string& name): CppUnit::TestCase(name)
{
}


TimerTest::~TimerTest() = default;


void TimerTest::testTimer()
{
	Timer t(100, 200);
	assertTrue (t.getStartInterval() == 100);
	assertTrue (t.getPeriodicInterval() == 200);

	Stopwatch sw;
	TimerCallback<TimerTest> tc(*this, &TimerTest::onTimer);
	// Only lower bounds, measured from one start: the timer runs at a fixed
	// rate, so it can never fire before 100, 300 and 500 ms, whereas no
	// scheduler can promise an upper bound on how late it fires under load.
	sw.start();
	t.start(tc);
	_event.wait(WAIT_TIMEOUT_MS);
	assertTrue (sw.elapsed() >= 80000);
	_event.wait(WAIT_TIMEOUT_MS);
	assertTrue (sw.elapsed() >= 280000);
	_event.wait(WAIT_TIMEOUT_MS);
	assertTrue (sw.elapsed() >= 480000);
	t.stop();
}


void TimerTest::testDuplicateStop()
{
	Timer t(100, 200);
	t.stop();
	t.stop();

	TimerCallback<TimerTest> tc(*this, &TimerTest::onTimer);
	t.start(tc);
	_event.wait(WAIT_TIMEOUT_MS);
	t.stop();
	t.stop();
}

void TimerTest::setUp()
{
}


void TimerTest::tearDown()
{
}


void TimerTest::onTimer(Timer& timer)
{
	_event.set();
}


CppUnit::Test* TimerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("TimerTest");

	CppUnit_addTest(pSuite, TimerTest, testTimer);
	CppUnit_addTest(pSuite, TimerTest, testDuplicateStop);

	return pSuite;
}
