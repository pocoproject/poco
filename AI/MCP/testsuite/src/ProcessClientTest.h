//
// ProcessClientTest.h
//
// Definition of the ProcessClientTest class, the tests of the ProcessClient.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ProcessClientTest_INCLUDED
#define ProcessClientTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class ProcessClientTest: public CppUnit::TestCase
{
public:
	ProcessClientTest() = delete;
	explicit ProcessClientTest(const std::string& name);
	~ProcessClientTest() override;

	void testRoundTrip();
	void testTimeout();
	void testLongestTimeout();
	void testServerEndsMidRequest();
	void testServerEndsAndPipesStayOpen();
	void testReplyBeforeTheServerEnds();
	void testWriteToEndedServer();
	void testWriteTimeoutCancels();
	void testCancelCall();
	void testCancelCheckThrows();
	void testKillEndsProcesses();
	void testKillEndsServerOfShell();
	void testProcessOutlivesServer();
	void testServerLeavesItsGroup();
	void testNoiseOnStandardOutput();
	void testCloseEndsServer();
	void testStubbornServerIsKilled();
	void testLongestGracePeriod();
	void testTerminationRequest();
	void testExitCodeMinusOne();
	void testServerCollectedElsewhere();
	void testIgnoredChildSignal();
	void testEnvironmentAndDirectory();
	void testClearedEnvironment();
	void testOversizedLine();
	void testOversizedNotification();
	void testUnreadableReply();
	void testTooManyValues();
	void testFloodBeforeTheReply();
	void testServerStopsReading();
	void testCloseWhileWriting();
	void testCloseEndsRequest();
	void testOverlappingClose();
	void testPipesAreNotInherited();
	void testProcessKeepsOutputOpen();
	void testCommandThatCannotRun();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	[[nodiscard]] static std::string serverPath();
};


#endif // ProcessClientTest_INCLUDED
