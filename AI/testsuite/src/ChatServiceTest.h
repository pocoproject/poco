//
// ChatServiceTest.h
//
// Definition of the ChatServiceTest class, the tests of ChatService and ChatEndpoint.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ChatServiceTest_INCLUDED
#define ChatServiceTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class ChatServiceTest: public CppUnit::TestCase
	/// Exercises the chat service and its HTTP interface.
{
public:
	ChatServiceTest() = delete;
	explicit ChatServiceTest(const std::string& name);
	~ChatServiceTest() override;

	void testTurn();
	void testToolCall();
	void testCancellableApprover();
	void testCancelWhileApproving();
	void testCancelFromAbort();
	void testNoProvider();
	void testModels();
	void testLongestTimes();
	void testModelsKept();
	void testModelsKeptWithoutListing();
	void testNoModel();
	void testFailover();
	void testModelsOfAnotherServer();
	void testTurnsDuringRetries();
	void testSettingsChangeDuringListing();
	void testSettingsChangeDuringTurns();
	void testOtherProviderChanges();
	void testServerKept();
	void testProviderWithoutListing();
	void testListingRefused();
	void testAnswerClearsFailure();
	void testErrorAnswerClearsFailure();
	void testThrowingHooks();
	void testFailureDetail();
	void testTraceOnlyInLog();
	void testProviderDetail();
	void testOneProbeAtATime();
	void testTurnsWaitForAnswer();
	void testTurnsWaitForFailure();
	void testCancelWaitingTurn();
	void testCancelAskingTurn();
	void testSettingsChangeDuringWait();
	void testProbeOfChangedSettings();
	void testCancel();
	void testCancelOwnTurn();
	void testSharedCancellation();
	void testCancelSearch();
	void testCancelListing();
	void testSelect();
	void testModelWithoutProvider();
	void testConfigure();
	void testKeyStaysAtItsAddress();
	void testEnvironmentKey();
	void testKeyUrls();
	void testRequestMembers();
	void testRequestMembersRefused();
	void testRequestMembersChange();
	void testStoreRefuses();
	void testSettingsJSON();
	void testDefaultProvider();
	void testProbeTimeout();
	void testEndpointHealth();
	void testEndpointStream();
	void testEndpointStreamHTTP10();
	void testEndpointTurnRequest();
	void testEndpointCancel();
	void testEndpointManage();
	void testEndpointRequestMembers();
	void testEndpointKeyAddress();
	void testEndpointCrossSite();
	void testEndpointAllowedHosts();
	void testEndpointParamsByPosition();
	void testEndpointOwnPage();
	void testEndpointOverTLS();
	void testEndpointLogsSender();
	void testEndpointRefusals();
	void testEndpointMaxMessages();
	void testEndpointMalformed();
	void testEndpointHeartbeat();
	void testEndpointHeartbeatBounds();
	void testStaleConnectionFailure();
	void testLateConnectionFailure();
	void testStaleAnswer();
	void testEndpointBodyBrokeOff();
	void testEndpointBodyFailed();
	void testProviderKind();
	void testTokenLimit();
	void testEndpointIdentity();
	void testEndpointWellFormed();
	void testEndpointFailureDetail();
	void testEndpointErrorClientGone();
	void testEndpointErrorDetail();
	void testEndpointTraceOnlyInLog();
	void testEndpointUnknownException();
	void testThrowingLogChannel();
	void testLogOfServerText();
	void testLogOfHostText();
	void testAskingLogChannel();
	void testEndpointClientGone();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // ChatServiceTest_INCLUDED
