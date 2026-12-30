//
// MCPHostTest.h
//
// Definition of the MCPHostTest class, the tests of MCPHost.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MCPHostTest_INCLUDED
#define MCPHostTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class MCPHostTest: public CppUnit::TestCase
{
public:
	MCPHostTest() = delete;
	explicit MCPHostTest(const std::string& name);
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
	void testCancelOfRunningCall();
	void testFailedCallFreesServer();
	void testFailedCallNamesNoAddress();
	void testExceptionsOfTheClient();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // MCPHostTest_INCLUDED
