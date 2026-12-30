//
// ObjectPoolTest.h
//
// Definition of the ObjectPoolTest class.
//
// Copyright (c) 2010-2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ObjectPoolTest_INCLUDED
#define ObjectPoolTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ObjectPoolTest: public CppUnit::TestCase
{
public:
	explicit ObjectPoolTest(const std::string& name);
	~ObjectPoolTest() override;

	void testObjectPool();
	void testObjectPoolWaitOnBorrowObject();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ObjectPoolTest_INCLUDED
