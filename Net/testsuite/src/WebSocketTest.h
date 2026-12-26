//
// WebSocketTest.h
//
// Definition of the WebSocketTest class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef WebSocketTest_INCLUDED
#define WebSocketTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "CppUnit/TestCase.h"


class WebSocketTest: public CppUnit::TestCase
{
public:
	explicit WebSocketTest(const std::string& name);
	~WebSocketTest() override;

	void testWebSocket();
	void testBufVecOverloadsRefused();
	void testReleaseSocketRefused();
	void testAbortConnection();
	void testWebSocketLarge();
	void testSocketStreamWritesBufferSizedFrames();
	void testSendFile();
	void testSendFileNB();
	void testWebSocketLargeInOneFrame();
	void testWebSocketNB();
	void testBlockingThenNonBlockingReceive();
	void testNonBlockingReceiveRetryWithLargerBuffer();
	void testNonBlockingThenBlockingReceive();
	void testNonBlockingThenBlockingReceiveCutShort();
	void testBlockingReceiveBufferedShortFrames();
	void testPayloadTooBigRejectedBeforeMask();
	void testPeerCloseAfterPartialHeader();
	void testPeerCloseAfterPartialHeaderNB();
	void testMalformedFrameUnmaskedClient();
	void testMalformedFrameRSV1Default();
	void testMalformedFrameRSV2Default();
	void testMalformedFrameRSV3Default();
	void testAllowedRSV1Accepted();
	void testMalformedFrameAllowedRSV1RejectRSV2();
	void testMalformedFrameReservedOpcode03();
	void testMalformedFrameReservedControlOpcode0B();
	void testMalformedFrameFragmentedControlPing();
	void testControlPing125Accepted();
	void testControlPongEmptyAccepted();
	void testTextWithoutFINAccepted();
	void testContinuationFrameAccepted();
	void testMalformedFrameControlPing126Rejected();
	void testMalformedFrameControlPing127Rejected();
	void testMalformedFrameClientRejectsMaskedServerFrame();
	void testMaskingKeyDiffersPerConnection();
	void testOrigin();
	void testAllowedOrigins();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void testOneLargeFrame(int msgSize);
	void peerCloseAfterPartialHeader(bool blocking);
	Poco::Net::StreamSocket connectWebSocket(const Poco::Net::SocketAddress& addr);
	int sendServerFrame(const std::string& frameBytes, int allowedRSV = 0, int bufferSize = 256, int* pFlags = nullptr, int* pReceived = nullptr);
};


#endif // WebSocketTest_INCLUDED
