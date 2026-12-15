#ifndef HTTPReactorServerTest_INCLUDED
#define HTTPReactorServerTest_INCLUDED

#include "CppUnit/TestCase.h"
#include <cstddef>

class HTTPReactorServerTest: public CppUnit::TestCase
{
public:
	HTTPReactorServerTest(const std::string& name);
	~HTTPReactorServerTest() override;

	void testBodyWithContentLength();
	void testBodyWithChunkedTransferEncoding();
	void testBodyReadTwice();
	void testMultipleRequests();
	void testKeepAliveRequests();
	void testStickyBufferWithBody();
	void testEmptyBody();
	void testLargeBody();
	void testChunkedMultipleChunks();
	void testMixedRequests();
	void testContentLengthZero();
	void testChunkedWithEmptyChunks();
	void testConcurrentRequests();
	void testUseSelfReactor();
	void testNotImplementedResponseWithKeepAlive();
	void testSendTimeoutParam();
	void testClientAbortKeepsServerAlive();
	void testHandlerExceptionKeepsServerAlive();
	void testOnErrorPreservesExceptionType();
	void testSendTimeoutClosesStalledClient();
	void testStopClosesConnections();
	void testStopClosesMultipleConnections();
	void testStopClosesConnectionsSelfReactor();
	void testReactorErrorClosesConnection();
	void testIncompleteRequestSizeLimit();
	void testNonBlockingRejected();
	void testChunkedSendTimeoutNoLastChunk();
	void testPipelinedRequestsAnsweredInOrder();
	void testPipelinedRequestsSplitOverReads();
	void testMalformedRequestBehindValidOneCloses();
	void testNoRequestHandledAfterConnectionClose();
	void testDataAfterConnectionCloseDiscarded();
	void testKeepAliveDisabledEndsConnection();
	void testResponseWithoutKeepAliveEndsConnection();
	void testHTTP10RequestEndsConnection();
	void testUpgradedSocketSendsAfterHandler();
	void testHandlerKeepAliveDoesNotOverrideClose();
	void testUnreadResponsesDoNotHoldReactor();
	void testUnreadSmallResponsesDoNotHoldReactor();
	void testStopWithUnreadResponses();
	void testDefaultSendTimeoutFreesReactor();
	void testAddressesOfPipelinedRequests();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void unreadResponsesDoNotHoldReactor(int requestCount, std::size_t bodySize);
		/// Sends requestCount pipelined requests, whose responses have bodies
		/// of bodySize bytes, on a connection that does not read them until
		/// the server no longer handles any. Then a second connection must be
		/// answered, and the first one must receive every response in order.
};

#endif // HTTPReactorServerTest_INCLUDED
