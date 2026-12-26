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
#include "CppUnit/TestCase.h"


class SecureStreamSocketTest: public CppUnit::TestCase
{
public:
	SecureStreamSocketTest(const std::string& name);
	~SecureStreamSocketTest();

	void testSendReceive();
	void testPeek();
	void testBufVecAndBufferOverloadsRefused();
	void testNB();
	void testSendFile();
	void testSendFileLarge();
	void testSendFileRange();
	void testShutdownBidirectional();
	void testStaleErrorQueue();
	void testHandshakeTimeout();
	void testDefaultCipherListRefusesAnonymousServer();
	void testClientRejectsAnonymousServer();
	void testRelaxedServerAcceptsClientWithoutCertificate();
	void testLoopbackPeerHostName();
	void testResolvedLoopbackNameIsVerified();
	void testLocalhostNameOnOtherAddress();
	void testPeerHostNameWithoutExtendedVerification();
	void testCompleteHandshakeVerifiesPeer();
	void testCompleteHandshakeVerifiesPeerNB();
	void testCompleteHandshakeAcceptsPeer();
	void testCompleteHandshakeWithoutPeerHostName();
	void testRejectedPeerStaysRejected();
	void testCompleteHandshakeRejectsAnonymousServer();
	void testServerCompleteHandshakeAcceptsClientCertificate();
	void testServerReceiveVerifiesClientCertificate();
	void testNoVerificationWithoutPeerAddress();
	void testReceiveAfterCloseNotifyStaleError();
	void testSendAfterShutdownStaleError();
	void testHandshakeAfterErrorStaleError();
	void testSendAfterHandshakeErrorNB();
#if defined(POCO_OS_FAMILY_UNIX)
	void testHandshakeInterruptedNoTimeout();
	void testConnectInterruptedNoTimeout();
	void testConnectInterruptedWithTimeout();
#endif

	void setUp();
	void tearDown();

	static CppUnit::Test* suite();

private:
};


#endif // SecureStreamSocketTest
