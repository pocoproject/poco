//
// LogStreamTest.h
//
// Definition of the LogStreamTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LogStreamTest_INCLUDED
#define LogStreamTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class LogStreamTest: public CppUnit::TestCase
{
public:
	explicit LogStreamTest(const std::string& name);
	~LogStreamTest() override;

	void testLogStream();
	void testByteFFKeepsStreamGood();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // LogStreamTest_INCLUDED
