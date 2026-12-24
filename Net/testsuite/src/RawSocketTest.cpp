//
// RawSocketTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RawSocketTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "TestRawSocket.h"
#include "Poco/Net/RawSocket.h"
#include "Poco/Net/RawSocketImpl.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timespan.h"
#include "Poco/Stopwatch.h"
#include <iostream>
#include <type_traits>
#include <utility>


using Poco::Net::Socket;
using Poco::Net::RawSocket;
using Poco::Net::RawSocketImpl;
using Poco::Net::DatagramSocket;
using Poco::Net::SocketAddress;
using Poco::Net::IPAddress;
using Poco::Net::InvalidSocketException;
using Poco::Timespan;
using Poco::Stopwatch;
using Poco::TimeoutException;
using Poco::InvalidArgumentException;
using Poco::IOException;


bool RawSocketTest::_probed = false;
bool RawSocketTest::_available = false;


RawSocketTest::RawSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


bool RawSocketTest::rawSocketsAvailable()
{
	if (!_probed)
	{
		_probed = true;
		try
		{
			RawSocket rs(IPAddress::IPv4);
			_available = true;
		}
		catch (Poco::Exception&)
		{
			std::cout << "Raw sockets not available (requires elevated privileges), tests skipped." << std::endl;
		}
	}
	return _available;
}


RawSocketTest::~RawSocketTest() = default;


void RawSocketTest::testEchoIPv4()
{
	if (!rawSocketsAvailable()) return;

	SocketAddress sa("127.0.0.1", 0);
	RawSocket rs(IPAddress::IPv4);
	rs.connect(sa);

	int n = rs.sendBytes("hello", 5);
	assertTrue (5 == n);

	char buffer[256] = "";
	unsigned char* ptr = reinterpret_cast<unsigned char*>(buffer);

	n = rs.receiveBytes(buffer, sizeof(buffer));
	int shift = ((buffer[0] & 0x0F) * 4);
	ptr += shift;

	assertTrue (5 == (n - shift));
	assertTrue ("hello" == std::string(reinterpret_cast<char*>(ptr), 5));

	rs.close();
}


void RawSocketTest::testSendToReceiveFromIPv4()
{
	if (!rawSocketsAvailable()) return;

	RawSocket rs(IPAddress::IPv4);

	int n = rs.sendTo("hello", 5, SocketAddress("127.0.0.1", 0));
	assertTrue (n == 5);

	char buffer[256] = "";
	unsigned char* ptr = reinterpret_cast<unsigned char*>(buffer);
	SocketAddress sa;
	n = rs.receiveFrom(buffer, sizeof(buffer), sa);
	int shift = ((buffer[0] & 0x0F) * 4);
	ptr += shift;

	assertTrue ((n - shift) == 5);
	assertTrue ("hello" == std::string(reinterpret_cast<char*>(ptr), 5));
	rs.close();
}


void RawSocketTest::testEchoIPv4Move()
{
	static_assert(std::is_nothrow_copy_constructible_v<RawSocket> && std::is_nothrow_copy_assignable_v<RawSocket>);
	static_assert(std::is_nothrow_move_constructible_v<RawSocket> && std::is_nothrow_move_assignable_v<RawSocket>);

	if (!rawSocketsAvailable()) return;

	SocketAddress sa("127.0.0.1", 0);
	RawSocket rs0 = RawSocket(IPAddress::IPv4);
	rs0.connect(sa);
	const auto* pImpl = rs0.impl();

	RawSocket rs(std::move(rs0));
	assertTrue (rs.impl() == pImpl);
	assertTrue (rs0.isNull()); // NOLINT(bugprone-use-after-move)

	int n = rs.sendBytes("hello", 5);
	assertTrue (5 == n);

	char buffer[256] = "";
	unsigned char* ptr = reinterpret_cast<unsigned char*>(buffer);

	n = rs.receiveBytes(buffer, sizeof(buffer));
	int shift = ((buffer[0] & 0x0F) * 4);
	ptr += shift;

	assertTrue (5 == (n - shift));
	assertTrue ("hello" == std::string(reinterpret_cast<char*>(ptr), 5));

	rs.close();
}


void RawSocketTest::testMove()
{
	TestRawSocket source;
	const auto* pImpl = source.impl();
	RawSocket rs(std::move(source));
	assertTrue (rs.impl() == pImpl);
	assertTrue (source.isNull());
	try
	{
		static_cast<void>(source.getBlocking()); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	RawSocket target = TestRawSocket();
	target = std::move(rs);
	assertTrue (target.impl() == pImpl);
	assertTrue (rs.isNull()); // NOLINT(bugprone-use-after-move)

	Socket socket = TestRawSocket();
	const auto* pSocketImpl = socket.impl();
	RawSocket converted(std::move(socket));
	assertTrue (converted.impl() == pSocketImpl);
	assertTrue (socket.isNull()); // NOLINT(bugprone-use-after-move)
	DatagramSocket datagram(SocketAddress::IPv4);
	try
	{
		const RawSocket incompatible(std::move(datagram));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (datagram.isNull());
	const RawSocket withoutImpl(std::move(socket));
	assertTrue (withoutImpl.isNull());

	try
	{
		converted = std::move(datagram);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (datagram.isNull());
	assertTrue (converted.impl() == pSocketImpl);
	converted = std::move(socket);
	assertTrue (converted.isNull());
	Socket other = TestRawSocket();
	const auto* pOtherImpl = other.impl();
	converted = std::move(other);
	assertTrue (converted.impl() == pOtherImpl);
	assertTrue (other.isNull()); // NOLINT(bugprone-use-after-move)
}


void RawSocketTest::setUp()
{
}


void RawSocketTest::tearDown()
{
}


CppUnit::Test* RawSocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RawSocketTest");

	CppUnit_addTest(pSuite, RawSocketTest, testEchoIPv4);
	CppUnit_addTest(pSuite, RawSocketTest, testSendToReceiveFromIPv4);
	CppUnit_addTest(pSuite, RawSocketTest, testEchoIPv4Move);
	CppUnit_addTest(pSuite, RawSocketTest, testMove);

	return pSuite;
}
