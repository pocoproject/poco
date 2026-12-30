//
// TCPReactorServerTest.h
//
// Definition of the TCPReactorServerTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TCPReactorServerTest_INCLUDED
#define TCPReactorServerTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Exception.h"
#include "CppUnit/TestCase.h"


class TCPReactorServerTest: public CppUnit::TestCase
{
public:
	explicit TCPReactorServerTest(const std::string& name);
	~TCPReactorServerTest() override;

	void testSuppliedSocket();
	void testNonBlockingRead();
	void testReadsPerEvent();
	void testReadsHeldData();
	void testDataBeforeErrorIsDelivered();
	void testCloseCallbackOnce();
	void testCloseCallbackThrows();
	void testCloseRemovesAllObservers();
	void testCallbackCloses();
	void testNoDelay();
	void testCloseAfterResponseDiscardsUntilClose();
	void testCloseAfterResponseIgnoresNotConnected();
	void testCloseAfterResponseDiscardLimit();
	void testSuspendCallsAgainWhenWritable();
	void testSuspendKeepsReceivedData();
	void testSuspendJoinsSmallReads();
	void testCloseAfterResponseDropsReceivedParts();
	void testClosedInAcceptCallback();
	void testSuspendedConnectionReset();
	void testSuspendedConnectionResetInReactor();
	void testResetDuringRegistration();
	void testSuspendedConnectionPendingLimit();
	void testHoldAndGiveBackBuffer();
	void testDiscardLimitAfterResponseFromHolderThread();
	void testHeldBufferLimitOnAppend();
	void testHeldBufferLimitReportedOnce();
	void testHeldBufferAppendWithinLimit();
	void testHeldBufferAppendsInParts();
	void testHeldBufferJoinsSmallReads();
	void testSendKeepsOutput();
	void testSendAboveLimitIsRefused();
	void testWaitForOutputSpaceReturnsAtOnce();
	void testWaitForOutputSpaceTimesOut();
	void testWaitForOutputSpaceWhilePeerReadsSlowly();
	void testWaitForOutputSpaceWhilePeerReads();
	void testWaitForOutputSpaceBehindFile();
	void testWaitForOutputSpaceRefused();
	void testSendAfterFailedSend();
	void testSendAfterClose();
	void testBlockingSendAfterClose();
	void testSendFileKeepsRegion();
	void testFileIsSentInParts();
	void testDrainErrorClosesOnce();
	void testResetWithKeptOutput();
	void testHandleCloseDiscardsOutput();
	void testDetachSendsKeptOutput();
	void testDetachSendsLargeFile();
	void testDetachSendsFileKeptFirst();
	void testDetachTimesOut();
	void testDetachTimesOutWithFile();
	void testDetachAfterFailedSend();
	void testMaxReadsPerEvent();
	void testContinuesInParts();
	void testEndOfInputWhileContinuing();
	void testStalledWhileContinuing();
	void testStalledWhileContinuingWithConnectionWatch();
	void testQueueEmptiedBySend();
	void testReadsWhileContinuing();
	void testEndOfInputWhileHeld();
	void testOutputSentCallback();
	void testOutputSentCallbackSendsStream();
	void testOutputSentCallbackNotAfterResponse();
	void testOutputSentCallbackBeforeSuspendedInput();
	void testOutputSentCallbackAtEndOfInput();
	void testOutputSentCallbackCloses();
	void testOutputSentCallbackNotAfterFailedSend();
	void testOutputSentCallbackThrows();
	void testOutputSentCallbackAfterHold();
	void testStalledBeforeOutputSentCallback();
	void testSlowReaderBeforeOutputSentCallback();
	void testHoldBufferWithKeptOutput();
	void testSmallSendsWhileKept();
	void testLargeSendWhileKept();
	void testEmptySend();
	void testSendFreesSpaceBeforeRefusal();
	void testSendFileShorterThanCount();
	void testCloseAfterResponseSendsOutput();
	void testCloseAfterResponseWithHalfClose();
	void testEndOfInputSendsOutput();
	void testEndOfInputWhileSuspended();
	void testResetAfterHalfCloseWithKeptOutput();
	void testCallbackExceptionSendsKeptOutput();
	void testReceiveErrorDiscardsKeptOutput();
	void testCallbackExceptionAfterFailedSend();
	void testCallbackTimeoutIsLoggedAsError();
	void testCallbackResetIsLoggedAsError();
	void testCallbackThrowsAfterClose();
	void testAddressQueryAfterResetIsNoError();
	void testCallbackThrowsOnError();
	void testSuspendedCallbackException();
	void testSuspendAfterEndOfInputCloses();
	void testHandleCloseResetsAfterResponse();
	void testStalledOutputClosedOnBusyReactor();
	void testStalledOutputClosedOnWorkerReactor();
	void testStalledOutputClosedOnIdleReactor();
	void testStalledFileOutputClosedOnIdleReactor();
	void testSlowProgressKeepsConnection();
	void testSlowReaderKeepsConnection();
	void testOutputWithoutSendTimeoutDoesNotStall();
	void testLaterSendTimeoutAppliesToNextOutput();
	void testConnectionWatchKeepsEntriesAfterDrain();
	void testAcceptorStopRemovesTimeoutHandler();
	void testHeldReactorKeepsReadingConnection();
	void testAcceptsDoNotHideStall();
	void testWritableConnectionClosesStalledOne();
	void testAcceptorSetsOutputLimit();
	void testInputTimeoutClosesIdleConnection();
	void testInputTimeoutKeepsConnectionWithWaitingData();
	void testInputTimeoutEndsSlowSender();
	void testNegativeInputTimeoutSetsNoLimit();
	void testInputTimeoutRunsFromEndOfKeptOutput();
	void testInputTimeoutSetAgainAfterEmptyRead();
	void testInputTimeoutNotWhileSuspendedOrHeld();
	void testInputTimeoutWhileConnectionsArrive();
	void testAcceptorDestroyedInCloseCallback();
	void testCloseAfterResponseTimeLimit();
	void testCloseAfterResponseMaxTime();
	void testExceptionEndsConnectionAfterResponse();
	void testExceptionClosesConnectionAtOnce();
	void testExceptionAfterEndOfInputWithKeptOutput();
	void testCallbackThrowsAfterPassingBufferOn();
	void testHolderFailsWhileCallbackThrows();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void dataBeforeErrorIsDelivered(bool blocking);
	void callbackCloses(bool nonBlocking);
	void closeAfterResponseDiscards(bool nonBlocking);
	void closeAfterResponseNotConnected(bool reset);
	void holdAndGiveBackBuffer(bool takeFirst);
	void appendKeptApartInParts(std::size_t limit, std::size_t heldSize, std::size_t sentSize);
		/// Checks that a held buffer takes what was sent one read at a time.
	void smallReadsJoined(bool holdBuffer);
		/// Checks that small reads made while suspended, or while the buffer is
		/// held, are passed on together, in parts of at most 4 KB.
	[[nodiscard]] bool acceptedNoDelay(const Poco::Net::TCPServerParams::Ptr& pParams);
		/// Returns whether TCP_NODELAY is set on a connection that a
		/// server with the given parameters has accepted.
	void detachSendsKeptOutput(std::size_t dataSize, std::size_t fileSize);
		/// Checks that detach() sends the kept output, data and a file of the
		/// given sizes, before the caller uses the socket.
	void slowProgressKeepsConnection(bool file);
		/// Checks that kept output, a file region if file is true, stalls only
		/// when the send timeout has passed since the socket took a part of it.
	void callbackExceptionIsLoggedAsError(const Poco::Exception& exc);
		/// Checks that an exception of the receive callback, whose connection is
		/// intact, is logged as an error.
	void closesStalledOutputOnBusyReactor(bool workerReactors);
		/// Checks that a connection whose kept output stalls is closed while
		/// another connection of the same reactor keeps the reactor busy.
	void closesStalledOutputOnIdleReactor(bool file);
		/// Checks that a connection whose kept output stalls closes itself on an
		/// idle reactor; the output is a file region if file is true, otherwise data.
};


#endif // TCPReactorServerTest_INCLUDED
