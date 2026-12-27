//
// LoggerTest.h
//
// Definition of the LoggerTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LoggerTest_INCLUDED
#define LoggerTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <string>

class LoggerTest: public CppUnit::TestCase
{
public:
	explicit LoggerTest(const std::string& name);
	~LoggerTest() override;

	void testLogger();
	void testFormat();
	void testFormatAny();
	void testDump();
	void testFormatThreadName();
	void testFormatStdThreadName();
	void testLoggerRefSurvivesShutdown();
	void testConcurrentChannelReplacement();
	void testConcurrentShutdown();
	void testLogDuringDestructionOfReplaced();
	void testGetDuringDestructionOfDetached();
	void testGetDuringDestroy();
	void testLookUpDuringUnregister();
	void testConcurrentSetLevel();
	void testReplacedChannelReleased();
	void testReplaceChannelWithMessageOnItsWay();
	void testReplaceFormatterWithMessageOnItsWay();
	void testReplacedChannelNotKeptByLaterMessage();
	void testChannelReplacesItself();
	void testLogWhileThreadEnds();
	void testShutdownDeliversQueued();
	void testShutdownDeliversToLogger();
	void testShutdownWithMessageOnItsWay();
	void testShutdownWhileChannelIsReleased();
	void testShutdownWithMessageStuck();
	void testShutdownDeliversReplacedByTarget();
	void testMessageThroughAfterShutdown();
	void testShutdownByChannel();
	void testShutdownByDestructor();
	void testSetPropertyChannelGone();
	void testSetPropertyChannelLetGo();
	void testReplacedAsyncChannelDeliversQueued();
	void testAsyncChannelBehindReplaced();
	void testAsyncChannelReplacedByItsTarget();
	void testAsyncChannelReplacedWhileTargetLogs();
	void testBackgroundThread();
	void testChannelsReleasedAtExit();
	void testMessageOnItsWayAtExit();
	void testMessageStuckAtExit();
	void testChannelEndsProgram();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	template <typename ThreadFactory>
	std::string doTestFormatThreadName(ThreadFactory makeThread);

	void doTestReleasedAtExit(const std::string& option, int count);
		/// Runs TestApp with the option, and tests that at its exit count
		/// messages are delivered and then the channels are released.
};


#endif // LoggerTest_INCLUDED
