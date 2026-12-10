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
#include "TestRawSocket.h"
#include "UDPEchoServer.h"
#include "Poco/Net/ICMPSocket.h"
#include "Poco/Net/ICMPPacket.h"
#include "Poco/Net/ICMPPacketImpl.h"
#include "Poco/Net/ICMPv4PacketImpl.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include "Poco/Stopwatch.h"
#include <iostream>
#include <vector>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>


using Poco::Net::Socket;
using Poco::Net::ICMPSocket;
using Poco::Net::DatagramSocket;
using Poco::Net::InvalidSocketException;
using Poco::Net::ICMPPacket;
using Poco::Net::ICMPPacketImpl;
using Poco::Net::ICMPv4PacketImpl;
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
using Poco::InvalidArgumentException;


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


void ICMPSocketTest::testValidReply()
{
	ICMPPacket packet(IPAddress::IPv4);

	// A raw socket receives the IPv4 header (20 bytes without options) before the ICMP header.
	constexpr std::size_t ipHeaderSize = 20;
	constexpr std::size_t typePos = ipHeaderSize + offsetof(ICMPv4PacketImpl::Header, type);
	constexpr std::size_t codePos = ipHeaderSize + offsetof(ICMPv4PacketImpl::Header, code);
	constexpr std::size_t idPos = ipHeaderSize + offsetof(ICMPv4PacketImpl::Header, id);
	std::vector<Poco::UInt8> buffer(ipHeaderSize + packet.packetSize());
	buffer[0] = 0x45; // version 4, header length 5 x 4 bytes
	std::memcpy(buffer.data() + ipHeaderSize, packet.packet(), packet.packetSize());
	const int length = static_cast<int>(buffer.size());
	int type = -1;
	int code = -1;

	// This process's own echo request, which a raw socket also receives when it pings a local address.
	assertEqual (static_cast<int>(ICMPv4PacketImpl::ECHO_REQUEST), buffer[typePos]);
	assertFalse (packet.validReplyID(buffer.data(), length));
	assertTrue (packet.errorDescription(buffer.data(), length, type, code).empty());

	buffer[typePos] = static_cast<Poco::UInt8>(ICMPv4PacketImpl::ECHO_REPLY);
	assertTrue (packet.validReplyID(buffer.data(), length));

	// The reply to another process.
	buffer[idPos] ^= 0xFF;
	assertFalse (packet.validReplyID(buffer.data(), length));
	assertTrue (packet.errorDescription(buffer.data(), length, type, code).empty());

	// An error message with the process id where an echo message has its id.
	buffer[typePos] = ICMPv4PacketImpl::DESTINATION_UNREACHABLE_TYPE;
	buffer[codePos] = static_cast<Poco::UInt8>(ICMPv4PacketImpl::HOST_UNREACHABLE);
	buffer[idPos] ^= 0xFF;
	assertFalse (packet.validReplyID(buffer.data(), length));
	assertFalse (packet.errorDescription(buffer.data(), length, type, code).empty());
	assertEqual (ICMPv4PacketImpl::DESTINATION_UNREACHABLE_TYPE, type);
	assertEqual (static_cast<int>(ICMPv4PacketImpl::HOST_UNREACHABLE), code);
}


void ICMPSocketTest::testReplyFromOtherAddress()
{
	if (!icmpAvailable()) return;

	ICMPSocket first(IPAddress::IPv4);
	// A short timeout keeps the skip quick where 127.0.0.2 does not answer (macOS).
	ICMPSocket second(IPAddress::IPv4, first.dataSize(), first.ttl(), 1000000);
	SocketAddress firstAddr("127.0.0.1:0");
	SocketAddress secondAddr("127.0.0.2:0");

	first.sendTo(firstAddr);
	first.receiveFrom(firstAddr);

	// The reply from 127.0.0.1, already queued on the second socket, must not end its wait.
	try
	{
		second.sendTo(secondAddr);
		second.receiveFrom(secondAddr);
	}
	catch (TimeoutException&)
	{
		std::cout << "No echo reply from " << secondAddr.toString() << ", test skipped." << std::endl;
	}
}


void ICMPSocketTest::testAssign()
{
	if (!icmpAvailable()) return;

	ICMPSocket s1(IPAddress::IPv4);
	ICMPSocket s2(s1);
}


void ICMPSocketTest::testMove()
{
	static_assert(std::is_nothrow_copy_constructible_v<ICMPSocket> && std::is_nothrow_copy_assignable_v<ICMPSocket>);
	static_assert(std::is_nothrow_move_constructible_v<ICMPSocket> && std::is_nothrow_move_assignable_v<ICMPSocket>);

	Socket movedFrom = DatagramSocket(SocketAddress::IPv4);
	const Socket taken(std::move(movedFrom));
	ICMPSocket withoutImpl(std::move(movedFrom)); // NOLINT(bugprone-use-after-move)
	assertTrue (withoutImpl.isNull());
	ICMPSocket moved(std::move(withoutImpl));
	assertTrue (moved.isNull());
	withoutImpl = std::move(moved);
	assertTrue (withoutImpl.isNull());
	moved = std::move(movedFrom); // NOLINT(bugprone-use-after-move)
	assertTrue (moved.isNull());

	DatagramSocket datagram(SocketAddress::IPv4);
	try
	{
		const ICMPSocket incompatible(std::move(datagram));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (datagram.isNull());
	try
	{
		withoutImpl = std::move(datagram);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (datagram.isNull());
	assertTrue (withoutImpl.isNull());

	TestRawSocket raw;
	try
	{
		const ICMPSocket incompatible(std::move(raw));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (raw.isNull());
	try
	{
		withoutImpl = std::move(raw);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (raw.isNull());
	assertTrue (withoutImpl.isNull());

	if (!icmpAvailable()) return;

	ICMPSocket source(IPAddress::IPv4);
	const auto* pImpl = source.impl();
	ICMPSocket s(std::move(source));
	assertTrue (s.impl() == pImpl);
	assertTrue (source.isNull());
	try
	{
		(void) source.dataSize(); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	ICMPSocket target(IPAddress::IPv4);
	target = std::move(s);
	assertTrue (target.impl() == pImpl);
	assertTrue (s.isNull()); // NOLINT(bugprone-use-after-move)

	Socket socket = ICMPSocket(IPAddress::IPv4);
	const auto* pSocketImpl = socket.impl();
	ICMPSocket converted(std::move(socket));
	assertTrue (converted.impl() == pSocketImpl);
	assertTrue (socket.isNull()); // NOLINT(bugprone-use-after-move)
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
	Socket other = ICMPSocket(IPAddress::IPv4);
	const auto* pOtherImpl = other.impl();
	converted = std::move(other);
	assertTrue (converted.impl() == pOtherImpl);
	assertTrue (other.isNull()); // NOLINT(bugprone-use-after-move)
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

	CppUnit_addTest(pSuite, ICMPSocketTest, testValidReply);
	CppUnit_addTest(pSuite, ICMPSocketTest, testReplyFromOtherAddress);
	CppUnit_addTest(pSuite, ICMPSocketTest, testSendToReceiveFrom);
	CppUnit_addTest(pSuite, ICMPSocketTest, testAssign);
	CppUnit_addTest(pSuite, ICMPSocketTest, testMove);
	CppUnit_addTest(pSuite, ICMPSocketTest, testMTULoopback);
	CppUnit_addTest(pSuite, ICMPSocketTest, testMTU);

	return pSuite;
}
