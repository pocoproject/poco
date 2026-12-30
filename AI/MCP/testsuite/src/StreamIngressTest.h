//
// StreamIngressTest.h
//
// Definition of the StreamIngressTest class, the tests of Server::serve().
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StreamIngressTest_INCLUDED
#define StreamIngressTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class StreamIngressTest: public CppUnit::TestCase
{
public:
	StreamIngressTest() = delete;
	explicit StreamIngressTest(const std::string& name);
	~StreamIngressTest() override;

	void testFraming();
	void testParseError();
	void testBatchRejected();
	void testOversizedLine();
	void testTooManyValues();
	void testOutputFailureStops();
	void testLogFailure();
	void testReplyWithoutJSONForm();
	void testNotificationsBeforeReply();
	void testCancelRequest();
	void testInvalidCancel();
	void testManyRequests();
	void testInputFailure();
	void testOneStream();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // StreamIngressTest_INCLUDED
