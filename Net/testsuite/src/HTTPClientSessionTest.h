//
// HTTPClientSessionTest.h
//
// Definition of the HTTPClientSessionTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPClientSessionTest_INCLUDED
#define HTTPClientSessionTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"
#include <ios>


namespace Poco::Net {

class HTTPClientSession;
class HTTPRequest;
class ServerSocket;
class StreamSocket;

} // namespace Poco::Net


class HTTPClientSessionTest: public CppUnit::TestCase
{
public:
	explicit HTTPClientSessionTest(const std::string& name);
	~HTTPClientSessionTest() override;

	void testGetSmall();
	void testGetSmallUnix();
	void testGetLarge();
	void testHead();
	void testPostSmallIdentity();
	void testPostLargeIdentity();
	void testPostSmallChunked();
	void testPostLargeChunked();
	void testKeepAlive();
	void testTrailer();
	void testProxy();
	void testProxyAuth();
	void testBypassProxy();
	void testExpectContinue();
	void testExpectContinueFail();
	void testProxyConfig();
	void testSetProxyProtocolValidation();
	void testSetProxyConfigValidation();
	void testProxySetters();
	void testProxyRequestPrefix();
	void testProxyNonTunnel();
	void testGlobalProxyConfig();
	void testGlobalProxyTunnel();
	void testBypassProxyExtended();
	void testResolvedAddress();
	void testSetResolvedAddressWhenConnectedThrows();
	void testResolvedAddressCleared();
	void testProxyIgnoresResolvedAddress();
	void testBypassedProxyUsesResolvedAddress();
	void testChunkedFramingErrorReconnects();
	void testInvalidRequestKeepsConnection();
	void testIncompleteFixedLengthResponse();
	void testCompleteFixedLengthResponse();
	void testFixedLengthResponseInPartsNonBlocking();
	void testUnreadFixedLengthResponseReconnects();
	void testUnreadBufferedFixedLengthResponseKeepsConnection();
	void testStrayResponseAfterBodyReconnects();
	void testServerCloseAfterResponseReconnects();
	void testUnreadChunkedResponseReconnects();
	void testMalformedUnreadChunkReconnects();
	void testUnreadCloseDelimitedResponseReconnects();
	void testUnreadChunkedTerminatorKeepsConnection();
	void testProxyTunnelIgnoresPreviousResponse();
	void testMalformedContentLengthResponse();
	void testDuplicateContentLengthResponse();
	void testDuplicateTransferEncodingResponse();
	void testContentLengthAndTransferEncodingResponse();
	void testNonChunkedTransferEncodingResponseReadsToClose();
	void testHeadResponseIgnoresFramingHeaders();
	void testConnectResponseIgnoresFramingHeaders();
	void testTimeoutAppliedToConnectedSocket();
	void testNonBlockingReceiveWithoutData();
	void testHeaderStreamWithoutData();
	void testHeaderStreamShortLine();
	void testResponseHeaderLineBufferBoundary();
	void testFailedBodySendReconnects();
	void testFailedBodySendClosesAdoptedSocket();
	void testIncompleteRequestBodyClosesAdoptedSocket();
	void testUnreadResponseBodyClosesAdoptedSocket();
	void testDataAfterResponseClosesAdoptedSocket();
	void testPeekResponseAfterFailedSendCloses();
	void testInterimResponsesSkipped();
	void testPeekResponseSkipsInterimResponses();
	void testPeekResponseRefusalAfterInterimResponse();
	void testSwitchingProtocolsResponseNotSkipped();
	void testInterimResponseWithoutFinalResponse();
	void testFailedBodySendNotRepeated();
	void testIncompleteRequestBodyReconnects();
	void testIncompleteRequestBodyWithoutResponseReconnects();
	void testShortRequestWriteClosesConnection();
	void testFailedChunkedHeaderSendThrows();
	void testExceptionLeavesOnlyItsChunkedRequestIncomplete();
	void testFailedReconnectIsNotRetried();
	void testServerKeepAliveTimeoutReconnects();
	void testServerKeepAliveTimeoutKeepsConnection();
	void testSessionKeepAliveTimeoutShorterThanServerReconnects();
	void testProxyTunnelIgnoresServerKeepAliveTimeout();
	void testServerKeepAliveTimeoutCountedFromResponse();
	void testServerKeepAliveTimeoutCountedFromPeekedResponse();
	void testServerKeepAliveTimeoutLessOneSecond();
	void testSocketMovedOut();
	void testResetDropsIncompleteRequest();
	void testResetDropsCompleteRequest();
	void testDestructorAfterResetSendsNothing();
	void testAbortDropsRequest();
	void testAbortAfterServerResetDropsRequest();
	void testProxyTunnelDropsRequest();
	void testResponseNotReceivedReconnects();
	void testPeekedResponseReceivedKeepsConnection();
	void testResponseNotReceivedClosesAdoptedSocket();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void assertNewConnectionServes(Poco::Net::HTTPClientSession& session, Poco::Net::ServerSocket& server, Poco::Net::HTTPRequest& request);
		/// Sends request on session and checks that it arrives on a new
		/// connection from server and that the response sent there is read.

	[[nodiscard]] Poco::Net::StreamSocket answerWithKeepAlive(Poco::Net::HTTPClientSession& session, Poco::Net::ServerSocket& server, Poco::Net::HTTPRequest& request, const std::string& keepAliveFields);
		/// Sends request on session, answers it on the connection accepted from server
		/// with an empty keep-alive response that also carries the given header fields,
		/// receives the response and returns the connection.

	std::string receiveHeader(Poco::Net::StreamSocket& peer);
		/// Returns the bytes received from peer up to and including the empty line
		/// that ends a request header. Fails if it does not arrive within 5 seconds.

	void assertReconnectAfterPartialRead(const std::string& firstResponse, std::streamsize bodyBytes);
		/// Reads bodyBytes of the body of firstResponse and checks
		/// that the next request is sent on a new connection without
		/// waiting for the rest of the body.

	void assertFramingRejected(const std::string& headers);
		/// Checks that a response with the given header fields is
		/// refused with a MessageException, that the session is closed,
		/// and that the next request is sent on a new connection.

	void assertFramingIgnored(const std::string& method, const std::string& uri);
		/// Checks that a 200 response with two Content-Length headers and
		/// a Transfer-Encoding header to a request with the given method
		/// is accepted with an empty body.

	Poco::Net::StreamSocket sendBodyUntilFailure(Poco::Net::HTTPClientSession& session, Poco::Net::ServerSocket& server);
		/// Sends a POST request with a 64 MiB body that the server does not read,
		/// until writing the body fails. Returns the accepted connection.

	std::string receiveUntilClosed(Poco::Net::StreamSocket& peer);
		/// Returns the bytes received from peer until the client closes the connection.
		/// Fails if the connection is not closed within 5 seconds.

	void assertBodyOnlyUntilClosed(Poco::Net::StreamSocket& peer);
		/// Reads the request from peer and checks that the client closes the connection
		/// and that only body bytes follow the request header.

	std::string sendWithShortWrite(const std::string& body);
		/// Sends a POST request with body on a session whose first write sends only
		/// part of its data. Checks that receiveResponse() throws a NetException,
		/// that the connection is closed and that the server received only the bytes
		/// of that write, with a single request header. Returns the body bytes received.

	using CloseFunction = void (Poco::Net::HTTPClientSession::*)();

	void assertRequestDropped(Poco::Net::HTTPRequest& request, const std::string& body, CloseFunction close);
		/// Calls close, which is reset() or abort(), while request and body are still in the
		/// buffer of the request stream. Checks that the server receives only the request sent after it.
};


#endif // HTTPClientSessionTest_INCLUDED
