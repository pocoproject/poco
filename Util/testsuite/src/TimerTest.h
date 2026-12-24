//
// TimerTest.h
//
// Definition of the TimerTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TimerTest_INCLUDED
#define TimerTest_INCLUDED


#include "Poco/Util/Util.h"
#include "CppUnit/TestCase.h"
#include "Poco/Util/TimerTask.h"
#include "Poco/Event.h"


class TimerTest: public CppUnit::TestCase
{
public:
	explicit TimerTest(const std::string& name);
	~TimerTest() override;

	void testScheduleTimestamp();
	void testScheduleClock();
	void testScheduleInterval();
	void testScheduleAtFixedRate();
	void testScheduleIntervalTimestamp();
	void testScheduleIntervalClock();
	void testCancel();
	void testCancelAllStop();
	void testCancelAllWaitStop();
	void testMultiCancelAllWaitStop();
	void testFunc();
	void testFuncCopiesLvalue();
	void testFuncMovesRvalue();
	void testIdle();
	void testDerivedConstructor();
	void testOSPriority();
	void testOSPriorityFailure();

	void setUp() override;
	void tearDown() override;

	void onTimer(Poco::Util::TimerTask& task);

	static CppUnit::Test* suite();

private:
	Poco::Event _event;
};


#endif // TimerTest_INCLUDED
