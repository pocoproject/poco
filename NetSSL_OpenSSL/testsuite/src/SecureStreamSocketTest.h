//
// SecureStreamSocketTest.h
//
// Definition of the SecureStreamSocketTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SecureStreamSocketTest_INCLUDED
#define SecureStreamSocketTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/SocketAddress.h"
#include "CppUnit/TestCase.h"


class SecureStreamSocketTest: public CppUnit::TestCase
{
public:
	explicit SecureStreamSocketTest(const std::string& name);
	~SecureStreamSocketTest() override;

	void testSendReceive();
	void testMove();
	void testMoveConversion();
	void testReleaseStreamSocketImpl();
	void testAttachWithoutContext();
	void testSocketStreamDirectReadsOnly();
	void testPeek();
	void testBufVecAndBufferOverloadsRefused();
	void testReleaseSocketRefused();
	void testNB();
	void testLazyHandshake();
	void testAttachInSocketReactor();
	void testBindClient();
	void testBindClientIPv6();
	void testSendFile();
	void testSendFileLarge();
	void testSendFileRange();
	void testSendFileFromStartAfterRead();
	void testSendFileNonBlockingRefused();
	void testShutdownBidirectional();
	void testPeerHostNameTooLong();
	void testServerNameEncodesIDN();
	void testServerNameEncodesIDNNB();
	void testServerNameRejectsInvalidIDN();
	void testStaleErrorQueue();
	void testHandshakeTimeout();
	void testDefaultCipherListRefusesAnonymousServer();
	void testClientRejectsAnonymousServer();
	void testRelaxedServerAcceptsClientWithoutCertificate();
	void testLoopbackPeerHostName();
	void testTunneledLoopbackPeerIsVerified();
	void testResolvedLoopbackNameIsVerified();
	void testLocalhostNameOnOtherAddressIsVerified();
	void testCompleteHandshakeVerifiesPeer();
	void testCompleteHandshakeVerifiesPeerNB();
	void testCompleteHandshakeAcceptsPeer();
	void testServerCompleteHandshakeVerifiesClientCertificate();
	void testServerHandshakeDripFeed();
	void testClientHandshakeDripFeed();
	void testHandshakeLeavesSocketBlocking();
	void testCloseAfterSendTimeout();
	void testCloseAfterSendAndReceiveTimeout();
	void testCloseAfterReceiveTimeout();
	void testCloseEndsBlockedReceive();
	void testShutdownEndsBlockedReceive();
	void testAbortEndsBlockedReceive();
	void testAbortEndsConnect();
	void testConnectDuringAbort();
	void testCloseWaitsForReceive();
	void testShutdownWaitsForShortReceive();
	void testShutdownWithoutPeerAnswer();
	void testShutdownWaitsForSendBuffer();
	void testShutdownWaitsForPeer();
	void testShutdownAfterReceiveError();
	void testShutdownAfterSendError();
	void testShutdownOnResetConnection();
	void testShutdownAfterReceiveTimeout();
	void testReceiveAfterFatalErrorStaleError();
	void testReceiveAfterCloseNotifyStaleError();
	void testSendAfterShutdownStaleError();
	void testAbortConnectionIdle();
	void testAbortConnectionDuringReceive();
	void testAbortConnectionDuringSend();
	void testCloseAfterAbortConnection();
	void testReceiveInterruptedNoTimeout();
	void testReceiveInterruptedWithTimeout();
	void testSendInterruptedNoTimeout();
	void testHandshakeInterruptedNoTimeout();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void checkServerName(const std::string& hostName, const std::string& expected, bool nonBlocking);
		/// Connects to a loopback server with the given peer host name and
		/// verifies the server name received in the TLS SNI extension.

	void bindAndConnect(const Poco::Net::SocketAddress& loopback, bool reuseAddress);
		/// Binds a client socket to the given loopback address, connects it
		/// to an echo server listening on that address and checks that the
		/// connection uses the bound socket.
};


#endif // SecureStreamSocketTest
