//
// AgentLoopTest.h
//
// Definition of the AgentLoopTest class, the tests of AgentLoop.
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AgentLoopTest_INCLUDED
#define AgentLoopTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class AgentLoopTest: public CppUnit::TestCase
{
public:
	AgentLoopTest() = delete;
	explicit AgentLoopTest(const std::string& name);
	~AgentLoopTest() override;

	void testTextOnly();
	void testToolRound();
	void testDoneOnEveryExit();
	void testProviderError();
	void testNoAnswer();
	void testCancelled();
	void testCancelDuringTools();
	void testToolResultCutAtCharacter();
	void testToolResultWellFormed();
	void testFinalRound();
	void testToolsUnchangedAcrossRounds();
	void testApprover();
	void testRequestContext();
	void testUnknownTool();
	void testConstruction();
	void testCutByTokenLimit();
	void testCutByFilterOrStopSequence();
	void testOtherStopReasonWithTools();
	void testMalformedToolCalls();
	void testResultByPosition();
	void testMalformedToolCallAnswered();
	void testMalformedToolCallCut();
	void testMalformedToolCallAfterFailure();
	void testMalformedToolCallsLimited();
	void testToolAddedDuringRun();
	void testApproverThrows();
	void testCancelWhileApproving();
	void testToolReplacedDuringRun();
	void testCallbackThrows();
	void testCallbackCancelsAndThrows();
	void testCallbackThrowsDuringCall();
	void testCallbackThrowsAtRoundLimit();
	void testResultLimits();
	void testResultTotals();
	void testErrorHasText();
	void testErrorWithNullPointer();
	void testRefusedImages();
	void testStructuredContentBesideMedia();
	void testStructuredContentRepeatsText();
	void testResultWithoutJSONForm();
	void testResultMovedFrom();
	void testToolThrows();
	void testDoneCarriesTheOutcome();
	void testToolSeesTheCancel();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // AgentLoopTest_INCLUDED
