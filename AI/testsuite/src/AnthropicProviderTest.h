//
// AnthropicProviderTest.h
//
// Definition of the AnthropicProviderTest class, the tests of AnthropicProvider.
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AnthropicProviderTest_INCLUDED
#define AnthropicProviderTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class AnthropicProviderTest: public CppUnit::TestCase
{
public:
	AnthropicProviderTest() = delete;
	explicit AnthropicProviderTest(const std::string& name);
	~AnthropicProviderTest() override;

	void testRequestBody();
	void testToolSchemaRoot();
	void testEmptySystemPrompt();
	void testURIJoin();
	void testStreamedText();
	void testStreamedToolUse();
	void testThinkingRoundTrip();
	void testCutStream();
	void testAnswerSize();
	void testAnswerSizeOfInputs();
	void testErrorEvent();
	void testHttpErrors();
	void testEarlyRefusal();
	void testRefusalDuringUpload();
	void testInterimAnswerDuringUpload();
	void testMalformedToolInput();
	void testPlacesOfToolCalls();
	void testEndTurnBesideToolCall();
	void testAppendToolResult();
	void testStructuredContent();
	void testToolResultContent();
	void testListModels();
	void testListModelsAfterLateConnect();
	void testCancelBeforeHeaders();
	void testCancelDuringStream();
	void testCancelDuringErrorText();
	void testCutErrorText();
	void testConcurrentCalls();
	void testCancelStress();
	void testCacheMarkers();
	void testRequestMembersAndHeaders();
	void testWithoutKey();
	void testCancelDuringUpload();
	void testCancelDuringConnect();
	void testCancelBeforeConnection();
	void testCancelAfterSocketChange();
	void testCancelDuringHandshake();
	void testCancelInCallbackOverTLS();
	void testCancelBlockedReadOverTLS();
	void testCutToolCall();
	void testThinkingSignatures();
	void testBlocksAsTheyCame();
	void testCompaction();
	void testRefusal();
	void testStopReasons();
	void testMessageDeltas();
	void testUsageDeltas();
	void testUnknownStopReason();
	void testUnreachable();
	void testFailedUpload();
	void testLongestTimeout();
	void testFailureWithoutMessage();
	void testProxyRefusal();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // AnthropicProviderTest_INCLUDED
