//
// HTTPTest.h
//
// Definition of the HTTPTest class, the tests of the HTTP client transport.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPTest_INCLUDED
#define HTTPTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class HTTPTest: public CppUnit::TestCase
	/// Exercises the HTTP client transport against the in-test TestHTTPHost.
{
public:
	HTTPTest() = delete;
	explicit HTTPTest(const std::string& name);
	~HTTPTest() override;

	void testRoundTrip();
	void testStandardHeaders();
	void testParamHeaders();
	void testUnsafeValuesEncoded();
	void testLongParamValues();
	void testInvalidAnnotationsDropped();
	void testErrorReplies();
	void testHttpStatus();
	void testForbiddenWithErrorBody();
	void testLocalHostWithoutProxy();
	void testEventStream();
	void testCutEventStream();
	void testBrokenEvent();
	void testBrokenEventOverTLS();
	void testResponseLimit();
	void testResponseValueLimit();
	void testEventAtResponseLimit();
	void testTimeout();
	void testTimeoutRange();
	void testLongestTimeout();
	void testEventStreamDeadline();
	void testCancelCall();
	void testCancelBeforeSending();
	void testDeadlineOverTLS();
	void testKeptAfterEventStream();
	void testOpenEventStream();
	void testOpenEventStreamOverTLS();
	void testStaleKeepAlive();
	void testLostAnswerNotRepeated();
	void testEarlyUnauthorized();
	void testRenewedOnAnotherConnection();
	void testRenewedOverTLS();
	void testRefusedOverTLS();
	void testEarlyTooLarge();
	void testEarlyTimeout();
	void testTimeoutOfKeptConnection();
	void testAnswersRefused();
	void testBodyBreaksOff();
	void testCutErrorText();
	void testCutUnauthorized();
	void testCutErrorReply();
	void testCutHeadOfRefusal();
	void testRefusedUpload();
	void testHeaderMismatch();
	void testReadsBoundedByTheTimeout();
	void testHeadBoundedByTheTimeout();
	void testStalledHeadBoundedByTheTimeout();
	void testFramingBoundedByTheTimeout();
	void testConnectBoundedByTheTimeout();
	void testHandshakeBoundedByTheTimeout();
	void testTunnelBoundedByTheTimeout();
	void testLateRequest();
	void testEventStreamFraming();
	void testLogShowsNoSecrets();
	void testListWhenLogChannelThrows();
	void testRequestHook();
	void testReplacedHandlerEndsAfterTheLock();
	void testEndpointWithoutPath();
	void testSessionFactory();
	void testHostlessSession();
	void testNullSession();
	void testHttpsNeedsInstantiator();
	void testEventStreamReader();
	void testReadAtMostStopsAtTheLimit();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // HTTPTest_INCLUDED
