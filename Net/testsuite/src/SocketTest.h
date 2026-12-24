//
// SocketTest.h
//
// Definition of the SocketTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SocketTest_INCLUDED
#define SocketTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/SocketDefs.h"
#include "CppUnit/TestCase.h"


class SocketTest: public CppUnit::TestCase
{
public:
	explicit SocketTest(const std::string& name);
	~SocketTest() override;

	void testEcho();
	void testPeek();
	void testMoveSocket();
	void testMoveStreamSocket();
	void testMoveServerSocket();
	void testMovedFromSocketThrows();
	void testCloseMovedFromSocket();
	void testMoveHolderInVector();
	void testMoveConversion();
	void testMoveSubclass();
	void testConversionsAreExplicit();
	void testSocketWithoutImpl();
	void testSwap();
	void testMovedFromAddress();
	void testPoll();
	void testPollModes();
	void testPollStress();
	void testAvailable();
	void testFIFOBuffer();
	void testConnect();
	void testConnectRefused();
	void testConnectRefusedNB();
	void testConnectRefusedWithTimeout();
	void testConnectTimeoutErrorNamesAddress();
	void testBindErrorNamesAddress();
	void testErrorNamesArgument();
	void testErrorWithoutArgumentKeepsText();
	void testNonBlocking();
	void testAddress();
	void testAssign();
	void testTimeout();
	void testBufferSize();
	void testOptions();
	void testOptionsAfterShutdown();
	void testPeerAddressAfterPeerReset();
	void testKeepAliveParams();

#if defined(POCO_TEST_DEPRECATED)
	void testSelect();
	void testSelect2();
	void testSelect3();
#endif

	void testEchoUnixLocal();
	void testUnixLocalAbstract();
	void testUseFd();
	void testReleaseSocket();
	void testSendFile();
	void testSendFileLarge();
	void testSendFileRange();
	void testSendFileTruncated();
	void testSendFileNonBlocking();
	void testSendFileTimeout();
	void testSendFileFromStartAfterRead();
	void testSendFileToSeveralPeers();
	void testSendFileFailedConnection();
	void testCloseOnExec();
	void testReceiveNonBlockingIgnoresTimeout();
	void testPollNegativeTimeoutBelowOneMillisecond();
	void testSelectNegativeTimeoutBelowOneMillisecond();
	void testSelectTimeoutBeyondIntMilliseconds();
	void testSelectClosedSocket();
	void testShutdownDuringClose();
	void testShutdownCloseStress();
	void testAbortConnectionDuringReceive();
	void testAbortConnectionDuringSend();
	void testAbortConnectionDuringSendFile();
#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX)
	void testAbortConnectionDuringAccept();
#endif
	void testAbortConnectionDuringPoll();
	void testAbortConnectionDuringConnect();
#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX)
	void testAbortConnectionDuringConnectNoTimeout();
#endif
	void testAbortConnectionBeforeConnect();
	void testAbortConnectionConnectStress();
	void testAbortConnectionClosed();
#if defined(POCO_OS_FAMILY_UNIX)
	void testSendRaisesNoSignal();
	void testShutdownEndsSendAfterPeerShutdownSend();
	void testReceiveInterruptedWithTimeout();
	void testReceiveWaitAllInterruptedKeepsTimeout();
	void testSendInterruptedWithTimeout();
	void testSendFileInterrupted();
	void testSendFileInterruptedTimeout();
	void testSendFileInterruptedSlowReader();
	void testReceiveFromInterruptedWithTimeout();
	void testAcceptInterruptedWithTimeout();
	void testReceiveInterruptedNoTimeout();
	void testPollInterruptedNoTimeout();
	void testSelectInterruptedNoTimeout();
	void testPollClosedDescriptor();
	void testPollAtFdLimit();
#if defined(MSG_DONTWAIT)
	void testReceiveDontWaitBlocking();
	void testSendDontWaitBlocking();
#endif
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
	void testPollInterruptedByClose();
	void testPollUrgentDataNotReadable();
#endif

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void onReadable(bool& b);
	void onWritable(bool& b);
	void assertSocketError(int code, const std::string& arg, const std::string& name, const std::string& message);
		/// Checks that SocketImpl::error() throws an exception with the
		/// given name and message for the code and argument.

	int _readableToNot = 0;
	int _notToReadable = 0;
	int _writableToNot = 0;
	int _notToWritable = 0;
};


#endif // SocketTest_INCLUDED
