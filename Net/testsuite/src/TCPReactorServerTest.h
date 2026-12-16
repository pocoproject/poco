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
#include "CppUnit/TestCase.h"


class TCPReactorServerTest: public CppUnit::TestCase
{
public:
	TCPReactorServerTest(const std::string& name);
	~TCPReactorServerTest() override;

	void testSuppliedSocket();
	void testNonBlockingRead();
	void testReadsPerEvent();
	void testReadsHeldData();
	void testDataBeforeErrorIsDelivered();
	void testCloseCallbackOnce();
	void testCallbackCloses();
	void testNoDelay();
	void testCloseAfterResponseDiscardsUntilClose();
	void testCloseAfterResponseIgnoresNotConnected();
	void testCloseAfterResponseDiscardLimit();
	void testSuspendCallsAgainWhenWritable();
	void testSuspendKeepsReceivedData();
	void testSuspendJoinsSmallReads();
	void testCloseAfterResponseDropsReceivedParts();
	void testSuspendedConnectionReset();
	void testSuspendedConnectionResetInReactor();
	void testSuspendedConnectionPendingLimit();
	void testCanSendPollsAfterBudget();
	void testHoldAndGiveBackBuffer();
	void testDiscardLimitAfterResponseFromHolderThread();
	void testHeldBufferLimitOnAppend();
	void testHeldBufferLimitReportedOnce();
	void testHeldBufferAppendWithinLimit();
	void testHeldBufferAppendsInParts();
	void testHeldBufferJoinsSmallReads();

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
};


#endif // TCPReactorServerTest_INCLUDED
