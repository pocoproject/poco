//
// SemaphoreTest.h
//
// Definition of the SemaphoreTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SemaphoreTest_INCLUDED
#define SemaphoreTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class SemaphoreTest: public CppUnit::TestCase
{
public:
	explicit SemaphoreTest(const std::string& name);
	~SemaphoreTest() override;

	void testInitZero();
	void testInitNonZero();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // SemaphoreTest_INCLUDED
