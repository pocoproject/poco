//
// ICMPSocketTest.h
//
// Definition of the ICMPSocketTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ICMPSocketTest_INCLUDED
#define ICMPSocketTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class ICMPSocketTest: public CppUnit::TestCase
{
public:
	explicit ICMPSocketTest(const std::string& name);
	~ICMPSocketTest() override;

	void testValidReply();
	void testPacketDataSizeLimit();
	void testPacketSetDataSizeLimit();
	void testReplyFromOtherAddress();
	void testReplyTimeSmallDataSize();
	void testSendToReceiveFrom();
	void testAssign();
	void testMove();
	void testMTULoopback();
	void testMTU();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	static bool icmpAvailable();
		/// ICMP sockets are raw sockets and need elevated privileges on most
		/// platforms; returns false when they cannot be created, so the tests
		/// skip instead of reporting an environment limitation as a failure.

	static bool _probed;
	static bool _available;
};


#endif // ICMPSocketTest_INCLUDED
