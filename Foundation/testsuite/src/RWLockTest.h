//
// RWLockTest.h
//
// Definition of the RWLockTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RWLockTest_INCLUDED
#define RWLockTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class RWLockTest: public CppUnit::TestCase
{
public:
	explicit RWLockTest(const std::string& name);
	~RWLockTest() override;

	void testLock();
	void testTryLock();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // RWLockTest_INCLUDED
