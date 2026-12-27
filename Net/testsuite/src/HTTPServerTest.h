//
// HTTPServerTest.h
//
// Definition of the HTTPServerTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPServerTest_INCLUDED
#define HTTPServerTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class HTTPServerTest: public CppUnit::TestCase
{
public:
	explicit HTTPServerTest(const std::string& name);
	~HTTPServerTest() override;

	void testIdentityRequest();
	void testFramingConflicts();
	void testPutIdentityRequest();
	void testChunkedRequest();
	void testIdentityRequestKeepAlive();
	void testChunkedRequestKeepAlive();
	void testMaxKeepAlive();
	void testKeepAliveTimeout();
	void test100Continue();
	void testRedirect();
	void testAuth();
	void testAuthQuotedRealm();
	void testNoAutoDecode();
	void testNotImpl();
	void testBuffer();
	void testFile();
	void testFileKeepAlive();
	void testEmptyFileKeepAlive();
	void testChunkedTrailer();
	void testChunkedFramingError();
	void testHeaderEndWithoutLF();
	void testIncompleteHeader();
	void testUnreadRequestBody();
	void testUnreadChunkedRequestBody();
	void testLargeUnreadRequestBody();
	void testResponseBeforeUnreadRequestBody();
	void testNonBlockingHandlerClosesConnection();
	void testSendFileOnNonBlockingSocket();
	void testFailedSendFileIsNetworkException();
	void testHandlerNonBlockingReadThenBlocking();
	void testIncompleteFixedLengthRequest();
	void testSocketTimeouts();
	void testFieldNameWhitespace();
	void testRedirectLineBreak();
	void testSendLineBreak();
	void testEchoDecodedLineBreak();
	void testSlowRequestHeader();
	void testSlowUnreadRequestBody();
	void testInvalidRequestHeaderClearsDeadline();
	void testFailedResponseWriteNotRepeated();
	void testParallelKeepAliveSessions();
	void testDestroyRunningSubclass();
	void testStopEndsIdleKeepAliveConnection();
	void testStopKeepsIdleConnectionOfOtherServer();
	void testStopKeepsRequestOfOtherServer();
	void testFactoryStopsConnectionWithoutServer();
	void testSocketMovedOut();
	void testSocketMovedOutThrows();
	void testSocketDetachedThrows();
	void testSocketDetachedThrowsMessageException();
	void testHandlerMessageExceptionOneResponse();
	void testHandlerMessageExceptionAfterResponse();
	void testHandlerNoMessageExceptionReported();
	void testExceptionLeavesChunkedBodyIncomplete();
	void testHandlerKeepAliveDoesNotOverrideClose();
	void testHeaderLineBufferBoundary();
	void testRequestLineBufferBoundary();
	void testLeadingBareLFBeforeRequestLine();
	void testStdExceptionGets500();
	void testExceptionAfterCutOffChunkedBody();
	void testSwitchingProtocolsWithoutDetachEndsConnection();
	void testResponseBeforeDiscardedInput();
	void testDiscardEndsWhileClientSends();
	void testResponseBeforeFurtherRequest();
	void testOpenClientHoldsNoThread();
	void testStopEndsDiscard();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void assertOnlyHandlerExceptionReported(const std::string& uri, const std::string& exceptionText);
		/// Requests uri with and without Connection: close and checks that the exception
		/// of its handler, with the given display text, is the only one reported.

	void assertOneResponseThenHandlerException(const std::string& uri, const std::string& statusLine, const std::string& exceptionText);
		/// Requests uri and checks that the client receives one response, which starts with statusLine,
		/// before the connection ends, and that the exception of its handler, with the given display text,
		/// is the only one reported.
};


#endif // HTTPServerTest_INCLUDED
