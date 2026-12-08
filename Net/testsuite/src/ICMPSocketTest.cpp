//
// ICMPSocketTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ICMPSocketTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "UDPEchoServer.h"
#include "Poco/Net/ICMPSocket.h"
#include "Poco/Net/ICMPPacketImpl.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timespan.h"
#include "Poco/Stopwatch.h"
#include <iostream>


using Poco::Net::Socket;
using Poco::Net::ICMPSocket;
using Poco::Net::ICMPPacketImpl;
using Poco::Net::SocketAddress;
using Poco::Net::IPAddress;
using Poco::Net::ICMPException;
using Poco::Timespan;
using Poco::Stopwatch;
using Poco::TimeoutException;
using Poco::Net::NetException;
using Poco::Net::ICMPException;
using Poco::Exception;
using Poco::TimeoutException;


bool ICMPSocketTest::_probed = false;
bool ICMPSocketTest::_available = false;


bool ICMPSocketTest::icmpAvailable()
{
	if (!_probed)
	{
		_probed = true;
		try
		{
			Poco::Net::ICMPSocket s(Poco::Net::IPAddress::IPv4);
			_available = true;
		}
		catch (Poco::Exception&)
		{
			std::cout << "ICMP sockets not available (requires elevated privileges), tests skipped." << std::endl;
		}
	}
	return _available;
}


ICMPSocketTest::ICMPSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


ICMPSocketTest::~ICMPSocketTest()
{
}


void ICMPSocketTest::testAssign()
{
	if (!icmpAvailable()) return;

	ICMPSocket s1(IPAddress::IPv4);
	ICMPSocket s2(s1);
}

void ICMPSocketTest::testSendToReceiveFrom()
{
	if (!icmpAvailable()) return;

	ICMPSocket ss(IPAddress::IPv4);

	SocketAddress sa("github.com", 0);
	SocketAddress sr(sa);

	try
	{
		ss.receiveFrom(sa);
		fail("must throw");
	}
	catch (ICMPException&) { }
	catch (TimeoutException&) { }
	catch (Exception&) { }

	ss.sendTo(sa);
	try
	{
		ss.receiveFrom(sa);
	}
	catch (TimeoutException&)
	{
		std::cout << "No echo reply from " << sa.toString() << ", test skipped." << std::endl;
		return;
	}

	assertTrue (sr.host().toString() == sa.host().toString());
	ss.close();
}


void ICMPSocketTest::testMTULoopback()
{
	if (!icmpAvailable()) return;

	try
	{
		Poco::UInt16 sz = ICMPPacketImpl::MAX_PAYLOAD_SIZE + 1;
		SocketAddress addr("127.0.0.1:0");
		Poco::UInt16 mtu = ICMPSocket::mtu(addr, sz);
		std::cout << addr.toString() << " : MTU=" << mtu << std::endl;
		assertTrue (mtu != 0 && mtu <= ICMPPacketImpl::MAX_PAYLOAD_SIZE);
		sz = ICMPPacketImpl::MAX_PAYLOAD_SIZE;
		mtu = ICMPSocket::mtu(addr, sz);
		std::cout << addr.toString() << " : MTU=" << mtu << std::endl;
		assertTrue (mtu != 0);
	}
	catch (Poco::NotImplementedException& ex)
	{
		std::cerr << ex.displayText() << std::endl;
	}
}


void ICMPSocketTest::testMTU()
{
	if (!icmpAvailable()) return;

	try
	{
		Poco::UInt16 sz = 1500;
		SocketAddress addr("github.com:0");
		Poco::UInt16 mtu = ICMPSocket::mtu(addr, sz);
		std::cout << addr.toString() << " : MTU=" << mtu << std::endl;
		// A remote host may drop large echo requests, so 0 (not measured) is not a failure.
		if (mtu == 0)
			std::cout << "Path MTU to " << addr.toString() << " not measured, check skipped." << std::endl;
		else
			assertTrue (mtu <= sz);
	}
	catch (Poco::NotImplementedException& ex)
	{
		std::cerr << ex.displayText() << std::endl;
	}
}


void ICMPSocketTest::setUp()
{
}


void ICMPSocketTest::tearDown()
{
}


CppUnit::Test* ICMPSocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ICMPSocketTest");

	CppUnit_addTest(pSuite, ICMPSocketTest, testSendToReceiveFrom);
	CppUnit_addTest(pSuite, ICMPSocketTest, testAssign);
	CppUnit_addTest(pSuite, ICMPSocketTest, testMTULoopback);
	CppUnit_addTest(pSuite, ICMPSocketTest, testMTU);

	return pSuite;
}
