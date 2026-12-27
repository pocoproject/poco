//
// StopwatchTest.h
//
// Definition of the StopwatchTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StopwatchTest_INCLUDED
#define StopwatchTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class StopwatchTest: public CppUnit::TestCase
{
public:
	explicit StopwatchTest(const std::string& name);
	~StopwatchTest() override;

	void testStopwatch();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // StopwatchTest_INCLUDED
