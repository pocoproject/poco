//
// ChannelTest.h
//
// Definition of the ChannelTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ChannelTest_INCLUDED
#define ChannelTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ChannelTest : public CppUnit::TestCase
{
public:
	explicit ChannelTest(const std::string& name);
	~ChannelTest() override;

	void testSplitter();
	void testSplitterAddSameChannelTwice();
	void testAsync();
	void testAsyncConcurrentReplacement();
	void testAsyncTargetThrows();
	void testAsyncErrorHandlerLogsToChannel();
	void testAsyncReopen();
	void testAsyncCloseDeliversQueued();
	void testAsyncCloseWhileLogging();
	void testAsyncCloseWhileTargetLogs();
	void testAsyncDropCountConcurrent();
	void testAsyncAppThreadLogsWhileHandling();
	void testFormatting();
	void testFormattingConcurrentReplacement();
	void testFormattingMessageKeepsItsPair();
	void testFormattingPairNeverTorn();
	void testFormattingRvalueInPlace();
	void testFormattingRvalueWithoutFormatter();
	void testFormattingConstLeavesMessage();
	void testFormattingRvalueFromLogger();
	void testConsole();
	void testStream();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ChannelTest_INCLUDED
