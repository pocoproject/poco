//
// SubscriptionTest.h
//
// Definition of the SubscriptionTest class, the tests of subscriptions/listen
// and of the notifications of a server.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SubscriptionTest_INCLUDED
#define SubscriptionTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class SubscriptionTest: public CppUnit::TestCase
{
public:
	SubscriptionTest() = delete;
	explicit SubscriptionTest(const std::string& name);
	~SubscriptionTest() override;

	void testListen();
	void testListChanges();
	void testResourceUpdates();
	void testAcknowledgedSubset();
	void testUnsubscribe();
	void testCloseSubscriptions();
	void testSubscriptionLastsUntilClosed();
	void testNoChangeMissedAfterAcknowledgement();
	void testSubscriptionLimit();
	void testListenRefused();
	void testDiscoverAdvertises();
	void testSinkThatThrows();
	void testServe();
	void testServeEndsSubscriptions();
	void testConcurrentSubscriptions();
	void testCloseWhilePublishing();
	void testCloseSubscriptionsTwice();
	void testClosedSubscriptionsLeaveRoom();
	void testInvalidListenKeepsSubscription();
	void testProgressAfterStreamFailure();
	void testServeWithConcurrentWriters();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // SubscriptionTest_INCLUDED
