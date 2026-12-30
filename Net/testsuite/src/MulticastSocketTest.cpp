//
// MulticastSocketTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MulticastSocketTest.h"


#ifdef POCO_NET_HAS_INTERFACE


#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "MulticastEchoServer.h"
#include "Poco/Net/MulticastSocket.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timespan.h"
#include "Poco/Stopwatch.h"
#include <type_traits>
#include <utility>


using Poco::Net::Socket;
using Poco::Net::MulticastSocket;
using Poco::Net::DatagramSocket;
using Poco::Net::StreamSocket;
using Poco::Net::SocketAddress;
using Poco::Net::IPAddress;
using Poco::Net::InvalidSocketException;
using Poco::Timespan;
using Poco::Stopwatch;
using Poco::TimeoutException;
using Poco::InvalidArgumentException;
using Poco::IOException;


MulticastSocketTest::MulticastSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


MulticastSocketTest::~MulticastSocketTest() = default;


void MulticastSocketTest::testMulticast()
{
	try
	{
		MulticastEchoServer echoServer;
		MulticastSocket ms(SocketAddress::IPv4);
		SocketAddress multicastAddress("234.2.2.2", 4040);
		ms.joinGroup(multicastAddress.host());
		ms.setReceiveTimeout(Poco::Timespan(5, 0));
		int n = ms.sendTo("hello", 5, echoServer.group());
		assertTrue (n == 5);
		char buffer[256];
		n = ms.receiveBytes(buffer, sizeof(buffer));
		assertTrue (n == 5);
		assertTrue (std::string(buffer, n) == "hello");
		ms.leaveGroup(multicastAddress.host());
		ms.close();
	}
	catch (Poco::NotImplementedException&)
	{
#if POCO_OS != POCO_OS_ANDROID
		throw;
#endif
	}
}


void MulticastSocketTest::testMove()
{
	static_assert(std::is_nothrow_copy_constructible_v<MulticastSocket> && std::is_nothrow_copy_assignable_v<MulticastSocket>);
	static_assert(std::is_nothrow_move_constructible_v<MulticastSocket> && std::is_nothrow_move_assignable_v<MulticastSocket>);

	MulticastSocket source(SocketAddress::IPv4);
	const auto* pImpl = source.impl();
	MulticastSocket ms(std::move(source));
	assertTrue (ms.impl() == pImpl);
	assertTrue (source.isNull());
	try
	{
		source.setLoopback(true); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	MulticastSocket target(SocketAddress::IPv4);
	target = std::move(ms);
	assertTrue (target.impl() == pImpl);
	assertTrue (ms.isNull()); // NOLINT(bugprone-use-after-move)

	Socket socket = DatagramSocket(SocketAddress::IPv4);
	const auto* pSocketImpl = socket.impl();
	MulticastSocket converted(std::move(socket));
	assertTrue (converted.impl() == pSocketImpl);
	assertTrue (socket.isNull()); // NOLINT(bugprone-use-after-move)
	StreamSocket stream(SocketAddress::IPv4);
	try
	{
		const MulticastSocket incompatible(std::move(stream));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (stream.isNull());
	const MulticastSocket withoutImpl(std::move(socket));
	assertTrue (withoutImpl.isNull());

	try
	{
		converted = std::move(stream);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (stream.isNull());
	assertTrue (converted.impl() == pSocketImpl);
	converted = std::move(socket);
	assertTrue (converted.isNull());
	Socket other = DatagramSocket(SocketAddress::IPv4);
	const auto* pOtherImpl = other.impl();
	converted = std::move(other);
	assertTrue (converted.impl() == pOtherImpl);
	assertTrue (other.isNull()); // NOLINT(bugprone-use-after-move)
}


void MulticastSocketTest::setUp()
{
}


void MulticastSocketTest::tearDown()
{
}


CppUnit::Test* MulticastSocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MulticastSocketTest");
#if (POCO_OS != POCO_OS_FREE_BSD) // TODO
	CppUnit_addTest(pSuite, MulticastSocketTest, testMulticast);
#endif
	CppUnit_addTest(pSuite, MulticastSocketTest, testMove);
	return pSuite;
}


#endif // POCO_NET_HAS_INTERFACE
