//
// ThreadTest.h
//
// Definition of the ThreadTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ThreadTest_INCLUDED
#define ThreadTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ThreadTest: public CppUnit::TestCase
{
public:
	explicit ThreadTest(const std::string& name);
	~ThreadTest() override;

	void testThread();
	void testNamedThread();
	void testCurrent();
	void testThreads();
	void testTryJoin();
	void testJoin();
	void testNotJoin();
	void testNotRun();
	void testNotRunJoin();
	void testTrySleep();
	void testThreadTarget();
	void testThreadFunction();
	void testThreadFunctor();
	void testStartFuncCopiesLvalue();
	void testStartFuncMovesRvalue();
	void testThreadStackSize();
	void testSleep();
	void testAffinity();
	void testInterrupt();
	void testStartFailureLeavesNoThread();
	void testStartWithPriority();
	void testStartNullTarget();
	void testSetPriorityFailureKeepsPriority();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ThreadTest_INCLUDED
