//
// DateTimeTest.h
//
// Definition of the DateTimeTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DateTimeTest_INCLUDED
#define DateTimeTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class DateTimeTest: public CppUnit::TestCase
{
public:
	explicit DateTimeTest(const std::string& name);
	~DateTimeTest() override;

	void testTimestamp();
	void testTimestampTimeOfDay();
	void testJulian();
	void testGregorian();
	void testConversions();
	void testStatics();
	void testCalcs();
	void testAMPM();
	void testRelational();
	void testArithmetics();
	void testSwap();
	void testUsage();
	void testSetYearDay();
	void testIsValid();
	void testDayOfWeek();
	void testIncrementDecrement();
	void testUTC();
	void testLeapSeconds();
	void testTM();
	void testInvalid();
	void testInvalidAssign();
	void testInvalidAssignJulianDay();
	void testInvalidJulianDay();
	void testInvalidArithmetics();
	void testConversionsAreExplicit();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // DateTimeTest_INCLUDED
