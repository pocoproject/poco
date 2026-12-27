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


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include "Poco/Timer.h"
#include "Poco/Event.h"


class TimerTest: public CppUnit::TestCase
{
public:
	explicit TimerTest(const std::string& name);
	~TimerTest() override;

	void testTimer();
	void testDuplicateStop();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

protected:
	void onTimer(Poco::Timer& t);

private:
	Poco::Event _event;
};


#endif // TimerTest_INCLUDED
