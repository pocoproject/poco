//
// DiscoverTest.h
//
// Definition of the DiscoverTest class, the tests of server/discover and of
// what a server checks in every request and adds to every result.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DiscoverTest_INCLUDED
#define DiscoverTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class DiscoverTest: public CppUnit::TestCase
{
public:
	DiscoverTest() = delete;
	explicit DiscoverTest(const std::string& name);
	~DiscoverTest() override;

	void testDiscover();
	void testDiscoverCapabilities();
	void testServerInfoOnEveryResult();
	void testCacheHints();
	void testMissingMeta();
	void testObjectsHeldByValue();
	void testUnsupportedVersion();
	void testInitializeRefused();
	void testInvalidIds();
	void testNotificationsGetNoReply();
	void testUnknownMethod();
	void testUnadvertisedCapabilities();
	void testContextFromMeta();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // DiscoverTest_INCLUDED
