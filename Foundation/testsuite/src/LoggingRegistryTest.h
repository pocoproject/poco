//
// LoggingRegistryTest.h
//
// Definition of the LoggingRegistryTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LoggingRegistryTest_INCLUDED
#define LoggingRegistryTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class LoggingRegistryTest: public CppUnit::TestCase
{
public:
	explicit LoggingRegistryTest(const std::string& name);
	~LoggingRegistryTest() override;

	void testRegister();
	void testReregister();
	void testUnregister();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // LoggingRegistryTest_INCLUDED
