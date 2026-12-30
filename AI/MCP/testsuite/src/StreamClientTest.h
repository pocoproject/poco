//
// StreamClientTest.h
//
// Definition of the StreamClientTest class, the tests of the StreamClient
// and of what it has from the Client.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StreamClientTest_INCLUDED
#define StreamClientTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class StreamClientTest: public CppUnit::TestCase
{
public:
	StreamClientTest() = delete;
	explicit StreamClientTest(const std::string& name);
	~StreamClientTest() override;

	void testRoundTrip();
	void testRequestCarriesMeta();
	void testPassesOverOtherMessages();
	void testErrorReply();
	void testCancelCall();
	void testCancelBetweenRequests();
	void testCancelBetweenInputs();
	void testCancelWhileClientIsBusy();
	void testCancelClosesStream();
	void testMalformedReplies();
	void testResultTypeRefused();
	void testEndOfStream();
	void testPagination();
	void testPageLimit();
	void testListValueLimit();
	void testInputRequiredIsSentAgain();
	void testInputRequiredLimit();
	void testInputHandlers();
	void testInputHandlerMissing();
	void testInputBeyondDeclaration();
	void testCallerMeta();
	void testClientInfo();
	void testResourcesAndPrompts();
	void testErrorReplyWithoutId();
	void testOversizedReply();
	void testUnreadableReply();
	void testTooManyValues();
	void testDiscoverMalformed();
	void testDiscoverChecksVersion();
	void testRefusedRevisionIsSentAgain();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // StreamClientTest_INCLUDED
