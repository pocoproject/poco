//
// LoggingFactoryTest.h
//
// Definition of the LoggingFactoryTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LoggingFactoryTest_INCLUDED
#define LoggingFactoryTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class LoggingFactoryTest: public CppUnit::TestCase
{
public:
	explicit LoggingFactoryTest(const std::string& name);
	~LoggingFactoryTest() override;

	void testBuiltins();
	void testCustom();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // LoggingFactoryTest_INCLUDED
