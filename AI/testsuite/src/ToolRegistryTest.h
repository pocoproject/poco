//
// ToolRegistryTest.h
//
// Definition of the ToolRegistryTest class, the tests of ToolRegistry.
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ToolRegistryTest_INCLUDED
#define ToolRegistryTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class ToolRegistryTest: public CppUnit::TestCase
{
public:
	ToolRegistryTest() = delete;
	explicit ToolRegistryTest(const std::string& name);
	~ToolRegistryTest() override;

	void testRegisterAndExecute();
	void testReplace();
	void testToolEndsAfterTheLock();
	void testRegisterIfAbsent();
	void testUnknownTool();
	void testExecutorThrows();
	void testToolsInOrder();
	void testRegistrationRefused();
	void testToolResultText();
	void testContextReachesTheHandler();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // ToolRegistryTest_INCLUDED
