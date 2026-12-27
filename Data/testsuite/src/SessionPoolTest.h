//
// SessionPoolTest.h
//
// Definition of the SessionPoolTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SessionPoolTest_INCLUDED
#define SessionPoolTest_INCLUDED


#include "Poco/Data/Data.h"
#include "CppUnit/TestCase.h"


class SessionPoolTest: public CppUnit::TestCase
{
public:
	explicit SessionPoolTest(const std::string& name);
	~SessionPoolTest() override;

	void testSessionPool();
	void testSessionPoolContainer();
	void testSessionPoolMovedFromSession();
	void testSessionPoolShutdown();
	void testSessionPoolDestroyed();
	void testSessionPoolPutBackFailure();
	void testSessionPoolSettingsRestored();
	void testSessionPoolTransaction();
	void testSessionPoolManualCommit();
	void testSessionPoolRollbackUnlocked();
	void testSessionPoolStatementAfterRelease();
	void testSessionPoolNotGoodClosed();
	void testPooledSessionNullHolder();
	void testSessionPoolContainerWaitsForAdd();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // SessionPoolTest_INCLUDED
