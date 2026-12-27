//
// ICMPClientTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ICMPClientTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/ICMPSocket.h"
#include "Poco/Net/ICMPClient.h"
#include "Poco/Net/ICMPEventArgs.h"
#include "Poco/Net/ICMPPacket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/AutoPtr.h"
#include "Poco/Delegate.h"
#include <sstream>
#include <iostream>
#include <cstring>


using Poco::Net::ICMPSocket;
using Poco::Net::ICMPClient;
using Poco::Net::ICMPEventArgs;
using Poco::Net::ICMPPacket;
using Poco::Net::SocketAddress;
using Poco::Net::IPAddress;
using Poco::Net::HostNotFoundException;
using Poco::InvalidArgumentException;
using Poco::Delegate;
using Poco::AutoPtr;


Poco::FastMutex ICMPClientTest::_mutex;


bool ICMPClientTest::_probed = false;
bool ICMPClientTest::_available = false;


bool ICMPClientTest::icmpAvailable()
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


ICMPClientTest::ICMPClientTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ICMPClientTest::~ICMPClientTest() = default;


void ICMPClientTest::testPingLoopback()
{
	if (!icmpAvailable()) return;

	assertTrue (ICMPClient::pingIPv4("127.0.0.1") > 0);

	Poco::Net::ICMPClient icmpClient(IPAddress::IPv4);

	registerDelegates(icmpClient);

	assertTrue (icmpClient.ping("127.0.0.1") > 0);

	unregisterDelegates(icmpClient);
	// wait for delegates to finish printing
	Poco::FastMutex::ScopedLock l(_mutex);
}


void ICMPClientTest::testPing()
{
	if (!icmpAvailable()) return;

	Poco::Net::ICMPClient icmpClient(IPAddress::IPv4);

	registerDelegates(icmpClient);

#if POCO_OS == POCO_OS_ANDROID
	assertTrue (icmpClient.ping("10.0.2.15", 4) > 0);
	assertTrue (icmpClient.ping("10.0.2.2", 4) > 0);
#else
	assertTrue (icmpClient.ping("github.com", 4) > 0);

	// warning: may fail depending on the existence of the addresses at test site
	// if so, adjust accordingly (i.e. specify non-existent or unreachable IP addresses)
	assertTrue (0 == icmpClient.ping("192.168.243.1"));
	assertTrue (0 == icmpClient.ping("10.11.12.13"));
#endif

	unregisterDelegates(icmpClient);
	// wait for delegates to finish printing
	Poco::FastMutex::ScopedLock l(_mutex);
}


void ICMPClientTest::testBigPingLoopback()
{
	if (!icmpAvailable()) return;

	assertTrue (ICMPClient::pingIPv4("127.0.0.1", 1, 96) > 0);

	Poco::Net::ICMPClient icmpClient(IPAddress::IPv4, 96);

	registerDelegates(icmpClient);

	assertTrue (icmpClient.ping("127.0.0.1", 1) > 0);

	unregisterDelegates(icmpClient);
	// wait for delegates to finish printing
	Poco::FastMutex::ScopedLock l(_mutex);
}


void ICMPClientTest::testBigPing()
{
	if (!icmpAvailable()) return;

	Poco::Net::ICMPClient icmpClient(IPAddress::IPv4, 96);

	registerDelegates(icmpClient);

#if POCO_OS == POCO_OS_ANDROID
	assertTrue (icmpClient.ping("10.0.2.15", 4) > 0);
	assertTrue (icmpClient.ping("10.0.2.2", 4) > 0);
#else
	assertTrue (icmpClient.ping("github.com", 4) > 0);

	// warning: may fail depending on the existence of the addresses at test site
	// if so, adjust accordingly (i.e. specify non-existent or unreachable IP addresses)
	assertTrue (0 == icmpClient.ping("192.168.243.1"));
	assertTrue (0 == icmpClient.ping("10.11.12.13"));
#endif

	unregisterDelegates(icmpClient);
	// wait for delegates to finish printing
	Poco::FastMutex::ScopedLock l(_mutex);
}


void ICMPClientTest::testPingConstAddress()
{
	if (!icmpAvailable()) return;

	const SocketAddress expected("127.0.0.1", 0);
	ICMPClient icmpClient(IPAddress::IPv4);
	assertTrue (icmpClient.ping(expected) > 0);
	assertTrue (icmpClient.ping(SocketAddress("127.0.0.1", 0)) > 0);
	assertTrue (ICMPClient::ping(expected, IPAddress::IPv4) > 0);
	assertTrue (ICMPClient::ping(SocketAddress("127.0.0.1", 0), IPAddress::IPv4) > 0);

	SocketAddress address(expected);
	assertTrue (icmpClient.ping(address) > 0);
	assertTrue (ICMPClient::ping(address, IPAddress::IPv4) > 0);
	assertTrue (address == expected);
}


void ICMPClientTest::testPacketTime()
{
	// In a reply, the time value follows the IPv4 header (20 bytes) and the
	// ICMP header (8 bytes): offset 28 is not aligned for struct timeval.
	alignas(8) Poco::UInt8 buffer[64] = {};
	buffer[0] = 0x45;
	struct timeval sent;
	sent.tv_sec = 1234567;
	sent.tv_usec = 890123;
	std::memcpy(buffer + 28, &sent, sizeof(sent));

	ICMPPacket packet(IPAddress::IPv4);
	const struct timeval received = packet.time(buffer, sizeof(buffer));
	assertTrue (received.tv_sec == sent.tv_sec);
	assertTrue (received.tv_usec == sent.tv_usec);

	// The headers fit, the time value does not.
	try
	{
		[[maybe_unused]] const struct timeval tv = packet.time(buffer, 28 + static_cast<int>(sizeof(sent)) - 1);
		fail("time value beyond the length must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	// The ICMP header does not fit.
	try
	{
		[[maybe_unused]] const struct timeval tv = packet.time(buffer, 24);
		fail("truncated header must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
}


void ICMPClientTest::registerDelegates(const ICMPClient& icmpClient)
{
	icmpClient.pingBegin += Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onBegin);
	icmpClient.pingReply += Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onReply);
	icmpClient.pingError += Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onError);
	icmpClient.pingEnd += Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onEnd);
}


void ICMPClientTest::unregisterDelegates(const ICMPClient& icmpClient)
{
	icmpClient.pingBegin -= Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onBegin);
	icmpClient.pingReply -= Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onReply);
	icmpClient.pingError -= Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onError);
	icmpClient.pingEnd -= Delegate<ICMPClientTest, ICMPEventArgs>(this, &ICMPClientTest::onEnd);
}


void ICMPClientTest::setUp()
{
}


void ICMPClientTest::tearDown()
{
}


void ICMPClientTest::onBegin(const void* pSender, ICMPEventArgs& args)
{
	Poco::FastMutex::ScopedLock l(_mutex);
	std::ostringstream os;
	os << std::endl << "Pinging " << args.hostName() << " [" << args.hostAddress() << "] with "
		<< args.dataSize() << " bytes of data:"
		<< std::endl << "-------------------------------------------------------" << std::endl;
	std::cout << os.str() << std::endl;
}


void ICMPClientTest::onReply(const void* pSender, ICMPEventArgs& args)
{
	Poco::FastMutex::ScopedLock l(_mutex);
	std::ostringstream os;
	os << "Reply from " << args.hostAddress()
		<< " bytes=" << args.dataSize()
		<< " time=" << args.replyTime() << "ms"
		<< " TTL=" << args.ttl();
	std::cout << os.str() << std::endl;
}


void ICMPClientTest::onError(const void* pSender, ICMPEventArgs& args)
{
	Poco::FastMutex::ScopedLock l(_mutex);
	std::ostringstream os;
	os << args.error();
	std::cerr << os.str() << std::endl;
}


void ICMPClientTest::onEnd(const void* pSender, ICMPEventArgs& args)
{
	Poco::FastMutex::ScopedLock l(_mutex);
	std::ostringstream os;
	int received = args.received();
	os << std::endl << "--- Ping statistics for " << args.hostAddress() << " ---"
		<< std::endl << "Packets: Sent=" << args.sent() << ", Received=" << received
		<< " Lost=" << args.repetitions() - received << " (" << 100.0 - args.percent() << "% loss),"
		<< std::endl << "Approximate round trip times in milliseconds: " << std::endl
		<< "Minimum=" << args.minRTT() << "ms, Maximum=" << args.maxRTT()
		<< "ms, Average=" << args.avgRTT() << "ms"
		<< std::endl << "-----------------------------------------------" << std::endl;
	std::cout << os.str() << std::endl;
}


CppUnit::Test* ICMPClientTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ICMPClientTest");

	CppUnit_addTest(pSuite, ICMPClientTest, testPingLoopback);
	CppUnit_addTest(pSuite, ICMPClientTest, testPing);
	CppUnit_addTest(pSuite, ICMPClientTest, testBigPingLoopback);
	CppUnit_addTest(pSuite, ICMPClientTest, testBigPing);
	CppUnit_addTest(pSuite, ICMPClientTest, testPingConstAddress);
	CppUnit_addTest(pSuite, ICMPClientTest, testPacketTime);

	return pSuite;
}
