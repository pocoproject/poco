//
// OpenAIResponsesProviderTest.h
//
// Definition of the OpenAIResponsesProviderTest class, the tests of OpenAIResponsesProvider.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef OpenAIResponsesProviderTest_INCLUDED
#define OpenAIResponsesProviderTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class OpenAIResponsesProviderTest: public CppUnit::TestCase
{
public:
	OpenAIResponsesProviderTest() = delete;
	explicit OpenAIResponsesProviderTest(const std::string& name);
	~OpenAIResponsesProviderTest() override;

	void testRequestBody();
	void testToolSchemaRoot();
	void testRequestMembersAndHeaders();
	void testStreamedText();
	void testSeveralMessages();
	void testToolCalls();
	void testArgumentsAsValue();
	void testMalformedToolCalls();
	void testIncomplete();
	void testEmptyAnswer();
	void testTextWithoutItems();
	void testRefusal();
	void testErrorInStream();
	void testCutStream();
	void testAnswerSize();
	void testAnswerSizeOfEvents();
	void testAnswerSizeOfInputs();
	void testOpenStream();
	void testUnreachable();
	void testHttpErrors();
	void testWholeResponse();
	void testAppendToolResult();
	void testAgentLoop();
	void testCallbackEndsRun();
	void testListModels();
	void testCancelBeforeHeaders();
	void testCancelDuringStream();
	void testCancelDuringErrorText();
	void testCutErrorText();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // OpenAIResponsesProviderTest_INCLUDED
