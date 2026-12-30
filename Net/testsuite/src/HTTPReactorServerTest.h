#ifndef HTTPReactorServerTest_INCLUDED
#define HTTPReactorServerTest_INCLUDED

#include "CppUnit/TestCase.h"
#include <cstddef>

class HTTPReactorServerTest: public CppUnit::TestCase
{
public:
	HTTPReactorServerTest() = delete;
	explicit HTTPReactorServerTest(const std::string& name, int handlerThreads = 0);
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
	void testHandlerExceptionIsAnsweredWith500();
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
	void testMalformedFramingEndsConnection();
	void testBodyInOneByteChunks();
	void testNoRequestHandledAfterConnectionClose();
	void testDataAfterConnectionCloseDiscarded();
	void testKeepAliveDisabledEndsConnection();
	void testResponseWithoutKeepAliveEndsConnection();
	void testHTTP10RequestEndsConnection();
	void testUpgradedSocketSendsAfterHandler();
	void testUpgradedSocketSendsAfterHandlerWithHandlerThreads();
	void testHandlerKeepAliveDoesNotOverrideClose();
	void testUnreadResponsesDoNotHoldReactor();
	void testUnreadResponsesDoNotHoldReactorWithHandlerThreads();
	void testUnreadSmallResponsesDoNotHoldReactor();
	void testStopWithUnreadResponses();
	void testStopWithUnreadResponsesWithHandlerThreads();
	void testStopWithUnreadResponsesAfterSendingSideClosed();
	void testStopWithUnreadResponsesWithTwoHandlerThreads();
	void testStopWithUnreadFileResponse();
	void testResetWhileFileSent();
	void testResetWhileFileSentWithHandlerThreads();
	void testFileSendTimeoutLogsNoErrorWithHandlerThreads();
	void testDefaultSendTimeoutFreesReactor();
	void testDefaultSendTimeoutFreesReactorWithHandlerThreads();
	void testAddressesOfPipelinedRequests();
	void testHandlersRunConcurrently();
	void testOneHandlerThreadServesEveryConnection();
	void testPipelinedRequestsWithHandlerThreads();
	void testRequestReceivedWhileHandled();
	void testRequestReceivedInPartWhileHandled();
	void testRequestsThenSendingSideClosed();
	void testClientLeavesDuringHandler();
	void testConnectionReleasedAfterHandler();
	void testRequestAboveQueueLimitIsRefused();
	void testRefusedClientThatDoesNotRead();
	void testDataLimitWhileRequestHandled();
	void testWebSocketWithHandlerThreads();
	void testRefusedUpgradeEndsConnection();
	void testReceiveTimeoutOfUpgradedSocketWithHandlerThreads();
	void testStopWithWebSocketOpen();
	void testStopWithRequestsInProgress();
	void testStopWithRequestsInProgressOnWorkerReactor();
	void testDestructorWithoutStop();
	void testHandlerThreadsParameter();
	void testHandlerThrowsAfterPartialResponse();
	void testHandlerTimeoutIsLoggedAsError();
	void testSlowClientDoesNotBlockOthers();
	void testPipelinedResponsesToSlowClient();
	void testNextRequestWaitsForKeptOutput();
	void testSendFileToSlowClient();
	void testResetBeforeFileResponseLogsNoError();
	void testResponseWithoutLengthToSlowClient();
	void testKeepAliveAfterResponseWithoutLength();
	void testKeepAliveAfterLastResponseWithoutLength();
	void testHandlerThrowsAfterKeptResponse();
	void testRequestErrorAfterKeptResponse();
	void testHandlerThrowsAfterResponseWithoutLength();
	void testNoLimitKeepsWholeResponse();
	void testLimitWaitsForSlowClient();
	void testFailedWaitEndsConnection();
	void testFailedWaitResetsConnection();
	void testHalfCloseWithKeptOutput();
	void testMalformedRequestAfterKeptResponse();
	void testStopResetsKeptOutput();
	void testStopClosesFramedResponseGracefully();
	void testUpgradeInSynchronousMode();
	void testRefusedUpgradeInSynchronousMode();
	void testUpgradeHeadersOnOrdinaryRequest();
	void testExceptionLeavesChunkedBodyIncomplete();
	void testExceptionAfterDetachedSocket();
	void testExceptionWithUnreadInputSendsResponse();
	void testExceptionAfterFailedSendClosesAtOnce();
	void testExceptionAfterHalfCloseWithKeptOutput();
	void testDetachedSocketSendsAfterException();
	void testSwitchToOtherProtocol();
	void testConnectionStaysNonBlocking();
	void testStalledClientClosed();
	void testSmallWritesToSlowClient();
	void testConnectionWithoutRequestCloses();
	void testIdleConnectionClosesAfterKeepAliveTimeout();
	void testIncompleteHeaderCloses();
	void testHeaderSentByteByByteCloses();
	void testHeaderBehindLongHandler();
	void testHeaderReceivedWhileResponseKept();
	void testIncompleteBodyCloses();
	void testHeaderTimeoutDoesNotLimitBody();
	void testBodySentInPartsExtendsTimeout();
	void testZeroTimeoutEndsOnlyKeepAlive();
	void testKeepAliveTimeoutNotAfterLastResponse();
	void testHandlerLongerThanKeepAliveTimeout();
	void testResponseSlowerThanKeepAliveTimeout();
	void testMaxKeepAliveRequests();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void unreadResponsesDoNotHoldReactor(int requestCount, std::size_t bodySize, int handlerThreads);
		/// Sends requestCount pipelined requests, whose responses have bodies
		/// of bodySize bytes, on a connection that does not read them until
		/// the server no longer handles any. Then a second connection must be
		/// answered, and the first one must receive every response in order.
	void stopWithUnreadResponses(int handlerThreads, bool closeSendingSide);
		/// Stops the server while a client does not read its responses.
	void resetWhileFileSent(int handlerThreads);
	void defaultSendTimeoutFreesReactor(int handlerThreads);
	void dataLimitWhileRequestHandled(std::size_t excess);
	void stopWithRequestsInProgress(bool workerReactor);
	void upgradedSocketSendsAfterHandler(int handlerThreads);
	void keepAliveAfterResponseWithoutLength(bool secondRequest);
		/// A handler sends a body without a length and sets keep-alive again;
		/// with secondRequest, a further request follows on the connection.
	void slowClientReceivesResponse(const std::string& request, std::size_t bodySize);
		/// Sends the request on a connection that is read slowly after the
		/// response is written; the client must receive the whole response,
		/// then the end of the data.
	void upgradeHeadersOnOrdinaryRequest(const std::string& uri);
		/// Requests uri with the headers of a WebSocket handshake on a connection
		/// that does not read at first; the response must not hold the reactor,
		/// and a further request on the connection must be answered.

	const int _handlerThreads;
};


class HTTPReactorServerHandlerThreadsTest: public HTTPReactorServerTest
	/// Runs tests of HTTPReactorServerTest with handler threads.
{
public:
	HTTPReactorServerHandlerThreadsTest() = delete;
	explicit HTTPReactorServerHandlerThreadsTest(const std::string& name);

	static CppUnit::Test* suite();
};

#endif // HTTPReactorServerTest_INCLUDED
