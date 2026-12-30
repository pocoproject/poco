//
// ToolsTest.h
//
// Definition of the ToolsTest class, the tests of tools, their header
// annotations and their results.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ToolsTest_INCLUDED
#define ToolsTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class ToolsTest: public CppUnit::TestCase
{
public:
	ToolsTest() = delete;
	explicit ToolsTest(const std::string& name);
	~ToolsTest() override;

	void testToolsList();
	void testSchemasAreCopied();
	void testConcurrentReplies();
	void testKeptResultIsExtended();
	void testToolsCall();
	void testCallErrors();
	void testHandlerThrowIsToolError();
	void testHandlerRefusesCall();
	void testMissingCapability();
	void testProgress();
	void testRegistrationRefused();
	void testReplacedHandlerEndsAfterTheLock();
	void testHeaderAnnotations();
	void testSchemaHeldByValue();
	void testHeaderAnnotationLimits();
	void testToolResultForms();
	void testToolResultFromObject();
	void testToolResultNullPointer();
	void testToolResultCopied();
	void testToolResultMoved();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // ToolsTest_INCLUDED
