//
// ClockTest.h
//
// Definition of the ClockTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ClockTest_INCLUDED
#define ClockTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ClockTest: public CppUnit::TestCase
{
public:
	explicit ClockTest(const std::string& name);
	~ClockTest() override;

	void testClock();
	void testConversionIsExplicit();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ClockTest_INCLUDED
