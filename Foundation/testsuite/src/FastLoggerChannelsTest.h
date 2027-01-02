//
// FastLoggerChannelsTest.h
//
// Definition of the FastLoggerChannelsTest class.
//
// Copyright (c) 2004-2024, Applied Informatics Software Engineering GmbH.,
// Aleph ONE Software Engineering LLC
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FastLoggerChannelsTest_INCLUDED
#define FastLoggerChannelsTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class FastLoggerChannelsTest: public CppUnit::TestCase
{
public:
	explicit FastLoggerChannelsTest(const std::string& name);
	~FastLoggerChannelsTest() override;

	void testNullChannel();
	void testConsoleChannel();
	void testColorConsoleChannel();
	void testFileChannel();
	void testSimpleFileChannel();
	void testStreamChannel();
	void testFormattingChannel();
	void testAsyncChannel();
	void testSplitterChannel();
	void testEventChannelSkipped();
	void testLocalTimeDefault();
	void testTimesUtcHonored();
	void testTimestampLayout();
	void testSplitterChannelCycle();
	void testLocalTimeHourMatchesSystemClock();
	void testSplitterConsoleFileWritesFile();
	void testDirectApiStillFiltersWithPermissiveQuill();
	void testUnsupportedSettersThrow();
	void testFileRotationConflictThrows();
	void testPatternRepeatedFieldThrows();
	void testPatternDateSpecifiers();
	void testPatternLiteralPercent();
	void testSourceNameAfterSetChannel();
	void testSourceNameDefaultPattern();
	void testSourceNameBraces();
	void testSourceNameRoot();
	void testSourceNamePercentParenThrows();
	void testBridgedSourceWithOwnName();
	void testPatternLiteralBraces();
	void testSourceNameRootBraces();
	void testBridgedSourcePercentParen();
	void testBridgedSourceAfterShutdown();
	void testBridgedSourceInTwoFastLoggers();
	void testUTF8Text();
	void testFileRotationMissed();
#if defined(POCO_OS_FAMILY_UNIX)
	void testFileRotationLinkThrows();
#endif
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_SYSLOG_CHANNEL)
	void testSyslogChannel();
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
	void testEventLogChannel();
#endif

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FastLoggerChannelsTest_INCLUDED
