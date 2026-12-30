//
// OpenAIProviderTest.h
//
// Definition of the OpenAIProviderTest class, the tests of OpenAIProvider.
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef OpenAIProviderTest_INCLUDED
#define OpenAIProviderTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class OpenAIProviderTest: public CppUnit::TestCase
{
public:
	OpenAIProviderTest() = delete;
	explicit OpenAIProviderTest(const std::string& name);
	~OpenAIProviderTest() override;

	void testRequestBody();
	void testRequestIsWellFormed();
	void testNoTools();
	void testToolSchemaRoot();
	void testStreamedText();
	void testStreamedToolCalls();
	void testToolCallPieces();
	void testFinishWithoutDone();
	void testCutStream();
	void testErrorInStream();
	void testHttpErrors();
	void testMalformedArguments();
	void testMalformedCallInTurn();
	void testResultsWithoutIds();
	void testNothingToKeep();
	void testAppendToolResult();
	void testListModels();
	void testEmbeddings();
	void testEmbeddingsAsServersSendThem();
	void testEmbeddingsInParts();
	void testCancelEmbeddings();
	void testCancelReceivedEmbeddings();
	void testMalformedEmbeddings();
	void testManyValues();
	void testCancelBeforeHeaders();
	void testCancelDuringStream();
	void testCancelDuringErrorText();
	void testAnswerSize();
	void testAnswerSizeOfPieces();
	void testAnswerSizeOfInputs();
	void testCutErrorText();
	void testRefusal();
	void testContentFilter();
	void testRequestMembersAndHeaders();
	void testCutByLength();
	void testArgumentsAsTheyCame();
	void testArgumentsAsValues();
	void testReasoningGoesBack();
	void testReasoningDetailsGoBack();
	void testToolCallMembersGoBack();
	void testLocalHostWithoutProxy();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // OpenAIProviderTest_INCLUDED
