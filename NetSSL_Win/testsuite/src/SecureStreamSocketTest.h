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
	void testPeek();
	void testBufVecAndBufferOverloadsRefused();
	void testReleaseSocketRefused();
	void testNB();
	void testHandshakeTimeout();
	void testServerDropsPlainClient();
	void testClientLeavesPlainServer();
	void testLazyHandshake();
	void testBindClient();
	void testBindClientIPv6();
	void testDefaultCertificateHandler();
	void testLoopbackPeerHostName();
	void testTunneledLoopbackPeerIsVerified();
	void testResolvedLoopbackNameIsVerified();
	void testLocalhostNameOnOtherAddressIsVerified();
	void testPeerHostNameKeptOnClose();
	void testPeerHostNameNotTakenFromAddress();
	void testDataWithCloseNotify();
	void testCloseNotifyAlone();
	void testReceiveAfterShutdown();
	void testNonBlockingReceiveOfTicketWithData();
	void testEmptyRecordIsNotEndOfStream();
	void testCorruptedRecordThrows();
	void testOversizedRecordThrows();
	void testAvailableAfterFailedHandshake();
	void testCoalescedTicketAndData();
	void testReconnectAfterCloseNotify();
	void testAbortConnectionIdle();
	void testAbortConnectionDuringReceive();
	void testAbortEndsBlockedReceive();
	void testAbortEndsConnect();
	void testReceiveAfterAbort();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void bindAndConnect(const Poco::Net::SocketAddress& loopback, bool reuseAddress);
		/// Binds a client socket to the given loopback address, connects it
		/// to an echo server listening on that address and checks that the
		/// connection uses the bound socket.
};


#endif // SecureStreamSocketTest
