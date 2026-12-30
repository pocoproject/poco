//
// ServerTransportTest.h
//
// Definition of the ServerTransportTest class, the tests of the HTTP server
// transport.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ServerTransportTest_INCLUDED
#define ServerTransportTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class ServerTransportTest: public CppUnit::TestCase
	/// Exercises the HTTP server transport with requests sent as they are,
	/// and with the HTTP client of the library.
{
public:
	ServerTransportTest() = delete;
	explicit ServerTransportTest(const std::string& name);
	~ServerTransportTest() override;

	void testMethods();
	void testOrigin();
	void testContentType();
	void testAccept();
	void testAcceptOnSeveralLines();
	void testBodyLimit();
	void testLargestBodyLimit();
	void testValueLimit();
	void testMalformedBodies();
	void testNotifications();
	void testStandardHeaders();
	void testNameHeader();
	void testRepeatedHeaders();
	void testClientGoneCancels();
	void testStopCancels();
	void testClientGoneBehindRequest();
	void testClientGoneCancelsOverTLS();
	void testStopCancelsOverTLS();
	void testBodyBrokeOff();
	void testBodyCannotBeRead();
	void testParamHeaders();
	void testParamWithoutHeaderForm();
	void testLongParamValues();
	void testEncodedWords();
	void testDecodedHeadersRefused();
	void testMismatchLogEscapesHeaderName();
	void testOtherRevisions();
	void testReplyStatus();
	void testErrorTexts();
	void testEventStream();
	void testEventStreamNotOpened();
	void testEventStreamCarriesErrors();
	void testReplyWithoutJSONForm();
	void testEventStreamReplyWithoutJSONForm();
	void testNotificationWithoutJSONForm();
	void testNotificationsOfTheHost();
	void testSubscription();
	void testSubscriptionClosedByServer();
	void testSubscriptionKeepAlive();
	void testLongestKeepAlive();
	void testSubscriberMustAcknowledge();
	void testSubscriberMustAcknowledgeInSeconds();
	void testSubscriberGoneOverTLS();
	void testHalfCloseOfSubscriber();
	void testHalfCloseOfSubscriberOverTLS();
	void testHalfCloseOfCallerOverTLS();
	void testSubscriptionRefused();
	void testSubscriptionsSwitchedOff();
	void testSubscriptionOfFailingHost();
	void testSubscriptionOfSlowClient();
	void testSubscriptionEndsWhenLogChannelThrows();
	void testKeepAliveRefused();
	void testOtherListenErrorIsNot503();
	void testClientLeavesDuringProgress();
	void testFailedWriteCancelsOverTLS();
	void testRepliesWhenLogChannelThrows();
	void testProgressWhenLogChannelThrows();
	void testContext();
	void testBodyReadByHost();
	void testUnavailable();
	void testEndpointPath();
	void testClientRoundTrip();
	void testConcurrentRequests();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // ServerTransportTest_INCLUDED
