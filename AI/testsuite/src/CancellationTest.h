//
// CancellationTest.h
//
// Definition of the CancellationTest class, the tests of Cancellation.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CancellationTest_INCLUDED
#define CancellationTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class CancellationTest: public CppUnit::TestCase
{
public:
	CancellationTest() = delete;
	explicit CancellationTest(const std::string& name);
	~CancellationTest() override;

	void testCancelCallsEveryAbort();
	void testAbortAfterCancel();
	void testUnregistered();
	void testThrowingAbort();
	void testThrowingAbortInConstructor();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // CancellationTest_INCLUDED
