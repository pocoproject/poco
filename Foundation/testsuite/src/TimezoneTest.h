//
// TimezoneTest.h
//
// Definition of the TimezoneTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TimezoneTest_INCLUDED
#define TimezoneTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class TimezoneTest: public CppUnit::TestCase
{
public:
	explicit TimezoneTest(const std::string& name);
	~TimezoneTest() override;

	void testTimezone();
	void testUtcOffsetCaching();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TimezoneTest_INCLUDED
