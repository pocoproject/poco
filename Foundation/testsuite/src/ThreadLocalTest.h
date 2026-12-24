//
// ThreadLocalTest.h
//
// Definition of the ThreadLocalTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ThreadLocalTest_INCLUDED
#define ThreadLocalTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ThreadLocalTest: public CppUnit::TestCase
{
public:
	explicit ThreadLocalTest(const std::string& name);
	~ThreadLocalTest() override;

	void testLocality();
	void testAccessors();
	void testAggregate();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ThreadLocalTest_INCLUDED
