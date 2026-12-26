//
// TimestampTest.h
//
// Definition of the TimestampTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TimestampTest_INCLUDED
#define TimestampTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class TimestampTest: public CppUnit::TestCase
{
public:
	explicit TimestampTest(const std::string& name);
	~TimestampTest() override;

	void testTimestamp();
	void testConversionIsExplicit();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TimestampTest_INCLUDED
