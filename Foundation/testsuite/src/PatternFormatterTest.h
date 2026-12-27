//
// PatternFormatterTest.h
//
// Definition of the PatternFormatterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PatternFormatterTest_INCLUDED
#define PatternFormatterTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class PatternFormatterTest: public CppUnit::TestCase
{
public:
	explicit PatternFormatterTest(const std::string& name);
	~PatternFormatterTest() override;

	void testPatternFormatter();
	void testExtractBasename();
	void testMissingParameter();
	void testWeekdayOfFirstDate();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // PatternFormatterTest_INCLUDED
