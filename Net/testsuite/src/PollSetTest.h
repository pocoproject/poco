//
// PollSetTest.h
//
// Definition of the PollSetTest class.
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PollSetTest_INCLUDED
#define PollSetTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class PollSetTest: public CppUnit::TestCase
{
public:
	explicit PollSetTest(const std::string& name);
	~PollSetTest() override;

	void testAddUpdate();
	void testTimeout();
	void testPollNB();
	void testPoll();
	void testPollNoServer();
	void testPollClosedServer();
	void testPollSetWakeUp();
	void testClear();
	void testCloseOnExec();
	void testClosedSocketIsRejected();
	void testSocketWithoutImpl();
	void testClosedSocketIsNotReported();
	void testReusedDescriptorIsNotReported();
	void testReusedDescriptorGetsNewMode();
	void testAddAfterRemove();
	void testAddAfterClear();
	void testAddReopenedSocket();
	void testHas();
	void testRemoveClosedSocket();
	void testRemoveSocketWithSharedDescriptor();
	void testUpdateSocketWithSharedDescriptor();
	void testUpdateReopenedSocketWithReusedDescriptor();
	void testUpdateWhilePolling();
	void testRemoveWhileUpdated();
	void testUpdateBeforePoll();
	void testUpdateNotInSet();
	void testReplacedSocketGetsNoEventOfPredecessor();
	void testPollInterruptedNoTimeout();
	void testPollNegativeTimeoutBelowOneMillisecond();
	void testPollTimeoutBeyondIntMilliseconds();
	void testPollTimeoutWithFractionOfMillisecond();
	void testSocketAddedWhilePollingIsPolled();
	void testSocketAddedWhilePollingIsAlwaysReported();
	void testChangeWhilePollingDoesNotEndPoll();
	void testWakeUpAfterAddWhilePolling();
	void testResetIsReportedAsError();
	void testHalfCloseIsNotReportedAsError();
	void testShutdownSendIsNotReportedAsError();
	void testReadableAndWritableIsOneEntry();
	void testRemoveDeletesBothFilters();
	void testModeZeroIsNotPolled();
	void testModeZeroWhilePolling();
	void testErrorOnlyThenRead();
	void testClearWhilePolling();
	void testDestroyInChildProcess();
	void testDestroyWhilePolling();
	void testDestroyWhileWakingUp();
	void testWakeUpSocketIsNotShared();
	void testDescriptorNotBelowSetSize();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // PollSetTest_INCLUDED
