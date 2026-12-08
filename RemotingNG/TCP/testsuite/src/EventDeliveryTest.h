//
// EventDeliveryTest.h
//
// Definition of the EventDeliveryTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EventDeliveryTest_INCLUDED
#define EventDeliveryTest_INCLUDED


#include "Poco/RemotingNG/RemotingNG.h"
#include "CppUnit/TestCase.h"


class EventDeliveryTest: public CppUnit::TestCase
{
public:
	EventDeliveryTest() = delete;
	explicit EventDeliveryTest(const std::string& name);
	~EventDeliveryTest() override;

	void testEventOverSubscribingConnection();
	void testEventAfterReconnect();
	void testBoundTransportFailsOnClosedConnection();
	void testListenerReleasedAfterSubscriberLeaves();
	void testProxyWithInheritedEventsUnsubscribes();
#if defined(POCO_OS_FAMILY_UNIX)
	void testUnixDomainEventsAtListener();
#endif

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // EventDeliveryTest_INCLUDED
