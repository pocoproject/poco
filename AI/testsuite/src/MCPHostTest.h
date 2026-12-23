//
// MCPHostTest.h
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MCPHostTest_INCLUDED
#define MCPHostTest_INCLUDED


#include "CppUnit/TestCase.h"


class MCPHostTest: public CppUnit::TestCase
{
public:
	MCPHostTest() = delete;
	MCPHostTest(const std::string& name);
	~MCPHostTest() override;

	void testRegisterIntoOverHTTP();
	void testRegisterIntoOverStreams();
	void testNamesTheModelsRefuse();
	void testCollisions();
	void testResultPassesThrough();
	void testAddServerFailure();
	void testDuplicateLabel();
	void testServerWithoutTools();
	void testPrefixedNames();
	void testPrefixOfAnotherServer();
	void testCancelledRunCallsNoTool();
	void testCancelWhileServerIsBusy();
	void testFailedCallFreesServer();
	void testFailedCallNamesNoAddress();
	void testExceptionsOfTheClient();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // MCPHostTest_INCLUDED
