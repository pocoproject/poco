//
// IPAddressTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "IPAddressTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetworkInterface.h"
#include "Poco/Net/NetException.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Format.h"
#include "Poco/Exception.h"
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include <vector>


using Poco::Net::IPAddress;
using Poco::Net::NetworkInterface;
using Poco::Net::InvalidAddressException;
using Poco::NotImplementedException;
using Poco::AssertionViolationException;
using Poco::InvalidArgumentException;
using namespace std::string_literals;


IPAddressTest::IPAddressTest(const std::string& name): CppUnit::TestCase(name)
{
}


IPAddressTest::~IPAddressTest() = default;


void IPAddressTest::testStringConv()
{
	IPAddress ia01 = IPAddress("127.0.0.1");
	IPAddress ia1(std::move(ia01)); // NOLINT(performance-move-const-arg)
	assertTrue (ia1.family() == IPAddress::IPv4);
	assertTrue (ia1.toString() == "127.0.0.1");

	IPAddress ia02 = IPAddress("192.168.1.120");
	IPAddress ia2(std::move(ia02)); // NOLINT(performance-move-const-arg)
	assertTrue (ia2.family() == IPAddress::IPv4);
	assertTrue (ia2.toString() == "192.168.1.120");

	IPAddress ia3("255.255.255.255");
	assertTrue (ia3.family() == IPAddress::IPv4);
	assertTrue (ia3.toString() == "255.255.255.255");

	IPAddress ia4("0.0.0.0");
	assertTrue (ia4.family() == IPAddress::IPv4);
	assertTrue (ia4.toString() == "0.0.0.0");

	IPAddress ia5(24,  IPAddress::IPv4);
	assertTrue (ia5.family() == IPAddress::IPv4);
	assertTrue (ia5.toString() == "255.255.255.0");
}


void IPAddressTest::testStringConv6()
{
	IPAddress ia00 = IPAddress("::1");
	IPAddress ia0(std::move(ia00)); // NOLINT(performance-move-const-arg)
	assertTrue (ia0.family() == IPAddress::IPv6);
	assertTrue (ia0.toString() == "::1");

	IPAddress ia01 = IPAddress("1080:0:0:0:8:600:200a:425c");
	IPAddress ia1(std::move(ia01)); // NOLINT(performance-move-const-arg)
	assertTrue (ia1.family() == IPAddress::IPv6);
	assertTrue (ia1.toString() == "1080::8:600:200a:425c");

	IPAddress ia02 = IPAddress("1080::8:600:200A:425C");
	IPAddress ia2(std::move(ia02)); // NOLINT(performance-move-const-arg)
	assertTrue (ia2.family() == IPAddress::IPv6);
	assertTrue (ia2.toString() == "1080::8:600:200a:425c");

	IPAddress ia3("::192.168.1.120");
	assertTrue (ia3.family() == IPAddress::IPv6);
	assertTrue (ia3.toString() == "::192.168.1.120");

	IPAddress ia4("::ffff:192.168.1.120");
	assertTrue (ia4.family() == IPAddress::IPv6);
	assertTrue (ia4.toString() == "::ffff:192.168.1.120");

	// leading zero octet in the IPv4 part must not truncate the output
	for (const char* str : {"::0.1.2.3", "::0.0.0.6", "::ffff:0.1.2.3", "::ffff:0.0.0.0", "::", "::1"})
	{
		IPAddress ia(str);
		assertTrue (ia.toString() == str);
		assertTrue (IPAddress(ia.toString()) == ia);
	}

	IPAddress ia5(64, IPAddress::IPv6);
	assertTrue (ia5.family() == IPAddress::IPv6);
	assertTrue (ia5.toString() == "ffff:ffff:ffff:ffff::");

	IPAddress ia6(32, IPAddress::IPv6);
	assertTrue (ia6.family() == IPAddress::IPv6);
	assertTrue (ia6.toString() == "ffff:ffff::");

	IPAddress ia7("::");
	assertTrue (ia7.family() == IPAddress::IPv6);
	assertTrue (ia7.toString() == "::");
}


void IPAddressTest::testStringConv6IPv4()
{
	// IPv4-compatible and IPv4-mapped addresses are written with their IPv4
	// part, zero octets in any position included, and read back as the same
	// address: every combination of 0, 1 and 255 in the four octets.
	const unsigned char octets[] = {0, 1, 255};
	for (bool mapped: {false, true})
	{
		for (int n = 0; n < 81; ++n)
		{
			unsigned char bytes[16] = {};
			if (mapped) bytes[10] = bytes[11] = 0xFF;
			std::string ipv4;
			for (int i = 0, rest = n; i < 4; ++i, rest /= 3)
			{
				bytes[12 + i] = octets[rest % 3];
				if (i > 0) ipv4 += '.';
				ipv4 += std::to_string(bytes[12 + i]);
			}
			std::string expected = (mapped ? "::ffff:" : "::") + ipv4;
			if (!mapped && ipv4 == "0.0.0.0") expected = "::";
			if (!mapped && ipv4 == "0.0.0.1") expected = "::1";

			IPAddress ia(bytes, sizeof(bytes));
			assertEqual (expected, ia.toString());
			assertTrue (IPAddress(expected) == ia);
		}
	}
}


void IPAddressTest::testParse()
{
	IPAddress ip;
	assertTrue (IPAddress::tryParse("0.0.0.0", ip));
	assertTrue (IPAddress::tryParse("255.255.255.255", ip));
	assertTrue (IPAddress::tryParse("192.168.1.120", ip));
	assertTrue (!IPAddress::tryParse("192.168.1.280", ip));
	for (const char* zero: {"0", "00", "0x0", "0.0", "0.0.0"})
	{
		ip = IPAddress("10.0.0.1");
		assertTrue (IPAddress::tryParse(zero, ip));
		assertTrue (ip.isWildcard());
		assertTrue (IPAddress(zero).isWildcard());
	}
	assertFalse (IPAddress::tryParse("0.0.0.256", ip));
	assertFalse (IPAddress::tryParse("x", ip));

	ip = IPAddress::parse("192.168.1.120");
	try
	{
		ip = IPAddress::parse("192.168.1.280");
		fail("bad address - must throw");
	}
	catch (InvalidAddressException&)
	{
	}

	assertTrue (IPAddress::tryParse("::", ip));
	assertFalse (IPAddress::tryParse(":::", ip));
	assertTrue (IPAddress::tryParse("0::", ip));
	assertTrue (IPAddress::tryParse("0:0::", ip));
	assertTrue (IPAddress::tryParse("0:0:0::", ip));
	assertTrue (IPAddress::tryParse("0:0:0:0::", ip));
	assertTrue (IPAddress::tryParse("0:0:0:0:0::", ip));
	assertTrue (IPAddress::tryParse("0:0:0:0:0:0::", ip));
	assertTrue (IPAddress::tryParse("0:0:0:0:0:0:0::", ip));
	assertTrue (IPAddress::tryParse("0:0:0:0:0:0:0:0", ip));
	assertFalse (IPAddress::tryParse("0:0:0:0:0:0:0:0:", ip));
	assertFalse (IPAddress::tryParse("::0:0::", ip));
	assertFalse (IPAddress::tryParse("::0::0::", ip));

	for (const char* addr: {"::", "0::", "::0", "0:0:0:0:0:0:0:0", "0000:0000:0000:0000:0000:0000:0000:0000", "::0.0.0.0"})
	{
		assertTrue (IPAddress::tryParse(addr, ip));
		assertTrue (ip.isWildcard());
		assertTrue (IPAddress::parse(addr).isWildcard());
	}
	for (const char* addr: {"0:0:0", "0:0:0:0", "00000:0:0", "0:0:0:0:0:0:0:0:0", "0::0:0:0:0:0:0:0", "::%nonexistent0"})
	{
		assertFalse (IPAddress::tryParse(addr, ip));
		try
		{
			ip = IPAddress::parse(addr);
			fail(std::string(addr) + ": bad address - must throw");
		}
		catch (InvalidAddressException&)
		{
		}
	}
	const std::string wildcardWithNul("::\0junk", 7);
	assertFalse (IPAddress::tryParse(wildcardWithNul, ip));
	try
	{
		ip = IPAddress::parse(wildcardWithNul);
		fail("wildcard with embedded NUL - must throw");
	}
	catch (InvalidAddressException&)
	{
	}

	assertTrue (IPAddress::tryParse("::1", ip));
	assertTrue (IPAddress::tryParse("1080:0:0:0:8:600:200a:425c", ip));
	assertTrue (IPAddress::tryParse("1080::8:600:200a:425c", ip));
	assertTrue (IPAddress::tryParse("1080::8:600:200A:425C", ip));
	assertTrue (IPAddress::tryParse("1080::8:600:200a:425c", ip));
	assertTrue (IPAddress::tryParse("::192.168.1.120", ip));
	assertTrue (IPAddress::tryParse("::ffff:192.168.1.120", ip));
	assertTrue (IPAddress::tryParse("::ffff:192.168.1.120", ip));
	assertTrue (IPAddress::tryParse("ffff:ffff:ffff:ffff::", ip));
	assertTrue (IPAddress::tryParse("ffff:ffff::", ip));
}


void IPAddressTest::testParseWithFamily()
{
	assertTrue (IPAddress("192.168.1.120", IPAddress::IPv4).toString() == "192.168.1.120");
	assertTrue (IPAddress("255.255.255.255", IPAddress::IPv4).isBroadcast());
	assertTrue (IPAddress("1080::8:600:200a:425c", IPAddress::IPv6).toString() == "1080::8:600:200a:425c");

	for (const char* addr: {"", "0.0.0.0", " 0.0.0.0 ", "0"})
	{
		const IPAddress ip(addr, IPAddress::IPv4);
		assertTrue (ip.family() == IPAddress::IPv4);
		assertTrue (ip.isWildcard());
	}
	for (const char* addr: {"", "::", "0:0:0:0:0:0:0:0", "::0.0.0.0"})
	{
		const IPAddress ip(addr, IPAddress::IPv6);
		assertTrue (ip.family() == IPAddress::IPv6);
		assertTrue (ip.isWildcard());
	}

	const std::vector<std::pair<std::string, IPAddress::Family>> invalid
	{
		{"1.2.3.x", IPAddress::IPv4},
		{"192.168.1.280", IPAddress::IPv4},
		{"::1", IPAddress::IPv4},
		{"::", IPAddress::IPv4},
		{std::string("1.2.3.4\0junk", 12), IPAddress::IPv4},
		{"::zz", IPAddress::IPv6},
		{":::", IPAddress::IPv6},
		{"192.168.1.120", IPAddress::IPv6},
		{"0.0.0.0", IPAddress::IPv6},
		{std::string("::\0junk", 7), IPAddress::IPv6}
	};
	for (const auto& [addr, family]: invalid)
	{
		try
		{
			const IPAddress ip(addr, family);
			fail(addr + ": bad address - must throw");
		}
		catch (InvalidAddressException&)
		{
		}
	}
}


void IPAddressTest::testParseEmbeddedNul()
{
	IPAddress ip;
	std::vector<std::string> addrs{std::string("1.2.3.4\0junk", 12)};
	addrs.emplace_back("::1\0junk", 8);
	for (const auto& addr: addrs)
	{
		assertFalse (IPAddress::tryParse(addr, ip));
		try
		{
			ip = IPAddress::parse(addr);
			fail("address with embedded NUL - must throw");
		}
		catch (InvalidAddressException&)
		{
		}
	}
}


void IPAddressTest::testClassification()
{
	IPAddress ip1("0.0.0.0"); // wildcard
	assertTrue (ip1.isWildcard());
	assertTrue (!ip1.isBroadcast());
	assertTrue (!ip1.isLoopback());
	assertTrue (!ip1.isMulticast());
	assertTrue (!ip1.isUnicast());
	assertTrue (!ip1.isLinkLocal());
	assertTrue (!ip1.isSiteLocal());
	assertTrue (!ip1.isWellKnownMC());
	assertTrue (!ip1.isNodeLocalMC());
	assertTrue (!ip1.isLinkLocalMC());
	assertTrue (!ip1.isSiteLocalMC());
	assertTrue (!ip1.isOrgLocalMC());
	assertTrue (!ip1.isGlobalMC());

	IPAddress ip2("255.255.255.255"); // broadcast
	assertTrue (!ip2.isWildcard());
	assertTrue (ip2.isBroadcast());
	assertTrue (!ip2.isLoopback());
	assertTrue (!ip2.isMulticast());
	assertTrue (!ip2.isUnicast());
	assertTrue (!ip2.isLinkLocal());
	assertTrue (!ip2.isSiteLocal());
	assertTrue (!ip2.isWellKnownMC());
	assertTrue (!ip2.isNodeLocalMC());
	assertTrue (!ip2.isLinkLocalMC());
	assertTrue (!ip2.isSiteLocalMC());
	assertTrue (!ip2.isOrgLocalMC());
	assertTrue (!ip2.isGlobalMC());

	IPAddress ip3("127.0.0.1"); // loopback
	assertTrue (!ip3.isWildcard());
	assertTrue (!ip3.isBroadcast());
	assertTrue (ip3.isLoopback());
	assertTrue (!ip3.isMulticast());
	assertTrue (ip3.isUnicast());
	assertTrue (!ip3.isLinkLocal());
	assertTrue (!ip3.isSiteLocal());
	assertTrue (!ip3.isWellKnownMC());
	assertTrue (!ip3.isNodeLocalMC());
	assertTrue (!ip3.isLinkLocalMC());
	assertTrue (!ip3.isSiteLocalMC());
	assertTrue (!ip3.isOrgLocalMC());
	assertTrue (!ip3.isGlobalMC());

	IPAddress ip4("80.122.195.86"); // unicast
	assertTrue (!ip4.isWildcard());
	assertTrue (!ip4.isBroadcast());
	assertTrue (!ip4.isLoopback());
	assertTrue (!ip4.isMulticast());
	assertTrue (ip4.isUnicast());
	assertTrue (!ip4.isLinkLocal());
	assertTrue (!ip4.isSiteLocal());
	assertTrue (!ip4.isWellKnownMC());
	assertTrue (!ip4.isNodeLocalMC());
	assertTrue (!ip4.isLinkLocalMC());
	assertTrue (!ip4.isSiteLocalMC());
	assertTrue (!ip4.isOrgLocalMC());
	assertTrue (!ip4.isGlobalMC());

	IPAddress ip5("169.254.1.20"); // link local unicast
	assertTrue (!ip5.isWildcard());
	assertTrue (!ip5.isBroadcast());
	assertTrue (!ip5.isLoopback());
	assertTrue (!ip5.isMulticast());
	assertTrue (ip5.isUnicast());
	assertTrue (ip5.isLinkLocal());
	assertTrue (!ip5.isSiteLocal());
	assertTrue (!ip5.isWellKnownMC());
	assertTrue (!ip5.isNodeLocalMC());
	assertTrue (!ip5.isLinkLocalMC());
	assertTrue (!ip5.isSiteLocalMC());
	assertTrue (!ip5.isOrgLocalMC());
	assertTrue (!ip5.isGlobalMC());

	IPAddress ip6("192.168.1.120"); // site local unicast
	assertTrue (!ip6.isWildcard());
	assertTrue (!ip6.isBroadcast());
	assertTrue (!ip6.isLoopback());
	assertTrue (!ip6.isMulticast());
	assertTrue (ip6.isUnicast());
	assertTrue (!ip6.isLinkLocal());
	assertTrue (ip6.isSiteLocal());
	assertTrue (!ip6.isWellKnownMC());
	assertTrue (!ip6.isNodeLocalMC());
	assertTrue (!ip6.isLinkLocalMC());
	assertTrue (!ip6.isSiteLocalMC());
	assertTrue (!ip6.isOrgLocalMC());
	assertTrue (!ip6.isGlobalMC());

	IPAddress ip7("10.0.0.138"); // site local unicast
	assertTrue (!ip7.isWildcard());
	assertTrue (!ip7.isBroadcast());
	assertTrue (!ip7.isLoopback());
	assertTrue (!ip7.isMulticast());
	assertTrue (ip7.isUnicast());
	assertTrue (!ip7.isLinkLocal());
	assertTrue (ip7.isSiteLocal());
	assertTrue (!ip7.isWellKnownMC());
	assertTrue (!ip7.isNodeLocalMC());
	assertTrue (!ip7.isLinkLocalMC());
	assertTrue (!ip7.isSiteLocalMC());
	assertTrue (!ip7.isOrgLocalMC());
	assertTrue (!ip7.isGlobalMC());

	IPAddress ip8("172.18.1.200"); // site local unicast
	assertTrue (!ip8.isWildcard());
	assertTrue (!ip8.isBroadcast());
	assertTrue (!ip8.isLoopback());
	assertTrue (!ip8.isMulticast());
	assertTrue (ip8.isUnicast());
	assertTrue (!ip8.isLinkLocal());
	assertTrue (ip8.isSiteLocal());
	assertTrue (!ip8.isWellKnownMC());
	assertTrue (!ip8.isNodeLocalMC());
	assertTrue (!ip8.isLinkLocalMC());
	assertTrue (!ip8.isSiteLocalMC());
	assertTrue (!ip8.isOrgLocalMC());
	assertTrue (!ip8.isGlobalMC());
}


void IPAddressTest::testMCClassification()
{
	IPAddress ip1("224.0.0.100"); // well-known multicast
	assertTrue (!ip1.isWildcard());
	assertTrue (!ip1.isBroadcast());
	assertTrue (!ip1.isLoopback());
	assertTrue (ip1.isMulticast());
	assertTrue (!ip1.isUnicast());
	assertTrue (!ip1.isLinkLocal());
	assertTrue (!ip1.isSiteLocal());
	assertTrue (ip1.isWellKnownMC());
	assertTrue (!ip1.isNodeLocalMC());
	assertTrue (ip1.isLinkLocalMC()); // well known are in the range of link local
	assertTrue (!ip1.isSiteLocalMC());
	assertTrue (!ip1.isOrgLocalMC());
	assertTrue (!ip1.isGlobalMC());

	IPAddress ip2("224.1.0.100"); // link local unicast
	assertTrue (!ip2.isWildcard());
	assertTrue (!ip2.isBroadcast());
	assertTrue (!ip2.isLoopback());
	assertTrue (ip2.isMulticast());
	assertTrue (!ip2.isUnicast());
	assertTrue (!ip2.isLinkLocal());
	assertTrue (!ip2.isSiteLocal());
	assertTrue (!ip2.isWellKnownMC());
	assertTrue (!ip2.isNodeLocalMC());
	assertTrue (ip2.isLinkLocalMC());
	assertTrue (!ip2.isSiteLocalMC());
	assertTrue (!ip2.isOrgLocalMC());
	assertTrue (ip2.isGlobalMC()); // link local fall in the range of global

	IPAddress ip3("239.255.0.100"); // site local unicast
	assertTrue (!ip3.isWildcard());
	assertTrue (!ip3.isBroadcast());
	assertTrue (!ip3.isLoopback());
	assertTrue (ip3.isMulticast());
	assertTrue (!ip3.isUnicast());
	assertTrue (!ip3.isLinkLocal());
	assertTrue (!ip3.isSiteLocal());
	assertTrue (!ip3.isWellKnownMC());
	assertTrue (!ip3.isNodeLocalMC());
	assertTrue (!ip3.isLinkLocalMC());
	assertTrue (ip3.isSiteLocalMC());
	assertTrue (!ip3.isOrgLocalMC());
	assertTrue (!ip3.isGlobalMC());

	IPAddress ip4("239.192.0.100"); // org local unicast
	assertTrue (!ip4.isWildcard());
	assertTrue (!ip4.isBroadcast());
	assertTrue (!ip4.isLoopback());
	assertTrue (ip4.isMulticast());
	assertTrue (!ip4.isUnicast());
	assertTrue (!ip4.isLinkLocal());
	assertTrue (!ip4.isSiteLocal());
	assertTrue (!ip4.isWellKnownMC());
	assertTrue (!ip4.isNodeLocalMC());
	assertTrue (!ip4.isLinkLocalMC());
	assertTrue (!ip4.isSiteLocalMC());
	assertTrue (ip4.isOrgLocalMC());
	assertTrue (!ip4.isGlobalMC());

	IPAddress ip5("224.2.127.254"); // global unicast
	assertTrue (!ip5.isWildcard());
	assertTrue (!ip5.isBroadcast());
	assertTrue (!ip5.isLoopback());
	assertTrue (ip5.isMulticast());
	assertTrue (!ip5.isUnicast());
	assertTrue (!ip5.isLinkLocal());
	assertTrue (!ip5.isSiteLocal());
	assertTrue (!ip5.isWellKnownMC());
	assertTrue (!ip5.isNodeLocalMC());
	assertTrue (ip5.isLinkLocalMC()); // link local fall in the range of global
	assertTrue (!ip5.isSiteLocalMC());
	assertTrue (!ip5.isOrgLocalMC());
	assertTrue (ip5.isGlobalMC());
}


void IPAddressTest::testClassification6()
{
	IPAddress ip1("::"); // wildcard
	assertTrue (ip1.isWildcard());
	assertTrue (!ip1.isBroadcast());
	assertTrue (!ip1.isLoopback());
	assertTrue (!ip1.isMulticast());
	assertTrue (!ip1.isUnicast());
	assertTrue (!ip1.isLinkLocal());
	assertTrue (!ip1.isSiteLocal());
	assertTrue (!ip1.isWellKnownMC());
	assertTrue (!ip1.isNodeLocalMC());
	assertTrue (!ip1.isLinkLocalMC());
	assertTrue (!ip1.isSiteLocalMC());
	assertTrue (!ip1.isOrgLocalMC());
	assertTrue (!ip1.isGlobalMC());

	IPAddress ip3("::1"); // loopback
	assertTrue (!ip3.isWildcard());
	assertTrue (!ip3.isBroadcast());
	assertTrue (ip3.isLoopback());
	assertTrue (!ip3.isMulticast());
	assertTrue (ip3.isUnicast());
	assertTrue (!ip3.isLinkLocal());
	assertTrue (!ip3.isSiteLocal());
	assertTrue (!ip3.isWellKnownMC());
	assertTrue (!ip3.isNodeLocalMC());
	assertTrue (!ip3.isLinkLocalMC());
	assertTrue (!ip3.isSiteLocalMC());
	assertTrue (!ip3.isOrgLocalMC());
	assertTrue (!ip3.isGlobalMC());

	IPAddress ip4("2001:0db8:85a3:0000:0000:8a2e:0370:7334"); // unicast
	assertTrue (!ip4.isWildcard());
	assertTrue (!ip4.isBroadcast());
	assertTrue (!ip4.isLoopback());
	assertTrue (!ip4.isMulticast());
	assertTrue (ip4.isUnicast());
	assertTrue (!ip4.isLinkLocal());
	assertTrue (!ip4.isSiteLocal());
	assertTrue (!ip4.isWellKnownMC());
	assertTrue (!ip4.isNodeLocalMC());
	assertTrue (!ip4.isLinkLocalMC());
	assertTrue (!ip4.isSiteLocalMC());
	assertTrue (!ip4.isOrgLocalMC());
	assertTrue (!ip4.isGlobalMC());

	IPAddress ip5("fe80::21f:5bff:fec6:6707"); // link local unicast
	assertTrue (!ip5.isWildcard());
	assertTrue (!ip5.isBroadcast());
	assertTrue (!ip5.isLoopback());
	assertTrue (!ip5.isMulticast());
	assertTrue (ip5.isUnicast());
	assertTrue (ip5.isLinkLocal());
	assertTrue (!ip5.isSiteLocal());
	assertTrue (!ip5.isWellKnownMC());
	assertTrue (!ip5.isNodeLocalMC());
	assertTrue (!ip5.isLinkLocalMC());
	assertTrue (!ip5.isSiteLocalMC());
	assertTrue (!ip5.isOrgLocalMC());
	assertTrue (!ip5.isGlobalMC());

	IPAddress ip10("fe80::12"); // link local unicast
	assertTrue (!ip10.isWildcard());
	assertTrue (!ip10.isBroadcast());
	assertTrue (!ip10.isLoopback());
	assertTrue (!ip10.isMulticast());
	assertTrue (ip10.isUnicast());
	assertTrue (ip10.isLinkLocal());
	assertTrue (!ip10.isSiteLocal());
	assertTrue (!ip10.isWellKnownMC());
	assertTrue (!ip10.isNodeLocalMC());
	assertTrue (!ip10.isLinkLocalMC());
	assertTrue (!ip10.isSiteLocalMC());
	assertTrue (!ip10.isOrgLocalMC());
	assertTrue (!ip10.isGlobalMC());

	NetworkInterface::Map m = NetworkInterface::map(false, false);
	for (const auto& entry: m)
	{
#if defined(_WIN32)
		IPAddress ip11(Poco::format("fe80::1592:96a0:88bf:d2d7%%%u",
			entry.second.index())); // link local unicast scoped
#else
		IPAddress ip11(Poco::format("fe80::1592:96a0:88bf:d2d7%%%s",
			entry.second.adapterName())); // link local unicast scoped
#endif
		assertEqual (ip11.scope(), entry.second.index());
		assertTrue (!ip11.isWildcard());
		assertTrue (!ip11.isBroadcast());
		assertTrue (!ip11.isLoopback());
		assertTrue (!ip11.isMulticast());
		assertTrue (ip11.isUnicast());
		assertTrue (ip11.isLinkLocal());
		assertTrue (!ip11.isSiteLocal());
		assertTrue (!ip11.isWellKnownMC());
		assertTrue (!ip11.isNodeLocalMC());
		assertTrue (!ip11.isLinkLocalMC());
		assertTrue (!ip11.isSiteLocalMC());
		assertTrue (!ip11.isOrgLocalMC());
		assertTrue (!ip11.isGlobalMC());

#if defined(_WIN32)
		IPAddress ip12(Poco::format("fe80::1592:96a0:88bf:d2d7%%%u",
			entry.second.index())); // link local unicast scoped
#else
		IPAddress ip12(Poco::format("fe80::1592:96a0:88bf:d2d7%%%s",
			entry.second.adapterName())); // link local unicast scoped
#endif
		assertEqual (ip12.scope(), entry.second.index());
		assertTrue (!ip12.isWildcard());
		assertTrue (!ip12.isBroadcast());
		assertTrue (!ip12.isLoopback());
		assertTrue (!ip12.isMulticast());
		assertTrue (ip12.isUnicast());
		assertTrue (ip12.isLinkLocal());
		assertTrue (!ip12.isSiteLocal());
		assertTrue (!ip12.isWellKnownMC());
		assertTrue (!ip12.isNodeLocalMC());
		assertTrue (!ip12.isLinkLocalMC());
		assertTrue (!ip12.isSiteLocalMC());
		assertTrue (!ip12.isOrgLocalMC());
		assertTrue (!ip12.isGlobalMC());
	}

	IPAddress ip6("fec0::21f:5bff:fec6:6707"); // site local unicast (RFC 4291)
	assertTrue (!ip6.isWildcard());
	assertTrue (!ip6.isBroadcast());
	assertTrue (!ip6.isLoopback());
	assertTrue (!ip6.isMulticast());
	assertTrue (ip6.isUnicast());
	assertTrue (!ip6.isLinkLocal());
	assertTrue (ip6.isSiteLocal());
	assertTrue (!ip6.isWellKnownMC());
	assertTrue (!ip6.isNodeLocalMC());
	assertTrue (!ip6.isLinkLocalMC());
	assertTrue (!ip6.isSiteLocalMC());
	assertTrue (!ip6.isOrgLocalMC());
	assertTrue (!ip6.isGlobalMC());

	IPAddress ip7("fc00::21f:5bff:fec6:6707"); // site local unicast (RFC 4193)
	assertTrue (!ip7.isWildcard());
	assertTrue (!ip7.isBroadcast());
	assertTrue (!ip7.isLoopback());
	assertTrue (!ip7.isMulticast());
	assertTrue (ip7.isUnicast());
	assertTrue (!ip7.isLinkLocal());
	assertTrue (ip7.isSiteLocal());
	assertTrue (!ip7.isWellKnownMC());
	assertTrue (!ip7.isNodeLocalMC());
	assertTrue (!ip7.isLinkLocalMC());
	assertTrue (!ip7.isSiteLocalMC());
	assertTrue (!ip7.isOrgLocalMC());
	assertTrue (!ip7.isGlobalMC());

	IPAddress ip8("::ffff:127.0.0.1"); // IPv4-mapped loopback
	assertTrue (!ip8.isWildcard());
	assertTrue (!ip8.isBroadcast());
	assertTrue (ip8.isLoopback());
	assertTrue (!ip8.isMulticast());
	assertTrue (ip8.isUnicast());
	assertTrue (!ip8.isLinkLocal());
	assertTrue (!ip8.isSiteLocal());
	assertTrue (!ip8.isWellKnownMC());
	assertTrue (!ip8.isNodeLocalMC());
	assertTrue (!ip8.isLinkLocalMC());
	assertTrue (!ip8.isSiteLocalMC());
	assertTrue (!ip8.isOrgLocalMC());
	assertTrue (!ip8.isGlobalMC());

	IPAddress ip9("::ffff:127.255.255.254"); // IPv4-mapped loopback
	assertTrue (!ip9.isWildcard());
	assertTrue (!ip9.isBroadcast());
	assertTrue (ip9.isLoopback());
	assertTrue (!ip9.isMulticast());
	assertTrue (ip9.isUnicast());
	assertTrue (!ip9.isLinkLocal());
	assertTrue (!ip9.isSiteLocal());
	assertTrue (!ip9.isWellKnownMC());
	assertTrue (!ip9.isNodeLocalMC());
	assertTrue (!ip9.isLinkLocalMC());
	assertTrue (!ip9.isSiteLocalMC());
	assertTrue (!ip9.isOrgLocalMC());
	assertTrue (!ip9.isGlobalMC());

	// IPv4-mapped non-loopback (regression guard for #5050: previous
	// implementation always returned false here, but symmetrically
	// could have always returned true depending on the byte read).
	IPAddress ip13("::ffff:192.168.1.120");
	assertTrue (!ip13.isWildcard());
	assertTrue (!ip13.isBroadcast());
	assertTrue (!ip13.isLoopback());
	assertTrue (!ip13.isMulticast());
	assertTrue (ip13.isUnicast());
}


void IPAddressTest::testMCClassification6()
{
	IPAddress ip1("ff02:0:0:0:0:0:0:c"); // well-known link-local multicast
	assertTrue (!ip1.isWildcard());
	assertTrue (!ip1.isBroadcast());
	assertTrue (!ip1.isLoopback());
	assertTrue (ip1.isMulticast());
	assertTrue (!ip1.isUnicast());
	assertTrue (!ip1.isLinkLocal());
	assertTrue (!ip1.isSiteLocal());
	assertTrue (ip1.isWellKnownMC());
	assertTrue (!ip1.isNodeLocalMC());
	assertTrue (ip1.isLinkLocalMC());
	assertTrue (!ip1.isSiteLocalMC());
	assertTrue (!ip1.isOrgLocalMC());
	assertTrue (!ip1.isGlobalMC());

	IPAddress ip2("ff01:0:0:0:0:0:0:FB"); // node-local unicast
	assertTrue (!ip2.isWildcard());
	assertTrue (!ip2.isBroadcast());
	assertTrue (!ip2.isLoopback());
	assertTrue (ip2.isMulticast());
	assertTrue (!ip2.isUnicast());
	assertTrue (!ip2.isLinkLocal());
	assertTrue (!ip2.isSiteLocal());
	assertTrue (ip2.isWellKnownMC());
	assertTrue (ip2.isNodeLocalMC());
	assertTrue (!ip2.isLinkLocalMC());
	assertTrue (!ip2.isSiteLocalMC());
	assertTrue (!ip2.isOrgLocalMC());
	assertTrue (!ip2.isGlobalMC());

	IPAddress ip3("ff05:0:0:0:0:0:0:FB"); // site local unicast
	assertTrue (!ip3.isWildcard());
	assertTrue (!ip3.isBroadcast());
	assertTrue (!ip3.isLoopback());
	assertTrue (ip3.isMulticast());
	assertTrue (!ip3.isUnicast());
	assertTrue (!ip3.isLinkLocal());
	assertTrue (!ip3.isSiteLocal());
	assertTrue (ip3.isWellKnownMC());
	assertTrue (!ip3.isNodeLocalMC());
	assertTrue (!ip3.isLinkLocalMC());
	assertTrue (ip3.isSiteLocalMC());
	assertTrue (!ip3.isOrgLocalMC());
	assertTrue (!ip3.isGlobalMC());

	IPAddress ip4("ff18:0:0:0:0:0:0:FB"); // org local unicast
	assertTrue (!ip4.isWildcard());
	assertTrue (!ip4.isBroadcast());
	assertTrue (!ip4.isLoopback());
	assertTrue (ip4.isMulticast());
	assertTrue (!ip4.isUnicast());
	assertTrue (!ip4.isLinkLocal());
	assertTrue (!ip4.isSiteLocal());
	assertTrue (!ip4.isWellKnownMC());
	assertTrue (!ip4.isNodeLocalMC());
	assertTrue (!ip4.isLinkLocalMC());
	assertTrue (!ip4.isSiteLocalMC());
	assertTrue (ip4.isOrgLocalMC());
	assertTrue (!ip4.isGlobalMC());

	IPAddress ip5("ff1f:0:0:0:0:0:0:FB"); // global unicast
	assertTrue (!ip5.isWildcard());
	assertTrue (!ip5.isBroadcast());
	assertTrue (!ip5.isLoopback());
	assertTrue (ip5.isMulticast());
	assertTrue (!ip5.isUnicast());
	assertTrue (!ip5.isLinkLocal());
	assertTrue (!ip5.isSiteLocal());
	assertTrue (!ip5.isWellKnownMC());
	assertTrue (!ip5.isNodeLocalMC());
	assertTrue (!ip5.isLinkLocalMC());
	assertTrue (!ip5.isSiteLocalMC());
	assertTrue (!ip5.isOrgLocalMC());
	assertTrue (ip5.isGlobalMC());
}


void IPAddressTest::testIPv4MappedClassification()
{
	// An IPv4-mapped address is classified as the IPv4 address it carries,
	// because that is the address a socket sends to: a check that accepts one
	// of the two forms must not accept the other. ::ffff:169.254.169.254 and
	// ::ffff:10.0.0.1 were global unicast addresses to every function but
	// isLoopback().
	const auto flags = [](const IPAddress& address)
	{
		std::string text;
		for (bool flag: {address.isWildcard(), address.isBroadcast(), address.isLoopback(),
			address.isMulticast(), address.isUnicast(), address.isLinkLocal(), address.isSiteLocal(),
			address.isWellKnownMC(), address.isNodeLocalMC(), address.isLinkLocalMC(),
			address.isSiteLocalMC(), address.isOrgLocalMC(), address.isGlobalMC()})
		{
			text += flag ? '1' : '0';
		}
		return text;
	};

	for (const std::string& ipv4: {"0.0.0.0"s, "8.8.8.8"s, "10.0.0.1"s, "172.16.0.1"s, "172.31.255.255"s,
		"192.168.1.120"s, "169.254.169.254"s, "127.0.0.1"s, "127.255.255.254"s, "224.0.0.1"s, "224.0.1.1"s,
		"239.192.0.1"s, "239.255.0.1"s, "255.255.255.255"s})
	{
		const IPAddress mapped("::ffff:" + ipv4);
		assertTrue (mapped.family() == IPAddress::IPv6);
		assertTrue (mapped.isIPv4Mapped());
		assertEqual (ipv4 + ": " + flags(IPAddress(ipv4)), ipv4 + ": " + flags(mapped));
	}

	// The addresses a check of this kind is usually about.
	assertTrue (IPAddress("::ffff:169.254.169.254").isLinkLocal());
	assertTrue (IPAddress("::ffff:10.0.0.1").isSiteLocal());
	assertTrue (!IPAddress("::ffff:0.0.0.0").isUnicast());

	// An IPv4-compatible address, ::a.b.c.d, is not translated by any stack, so
	// it keeps the classification of the IPv6 address it is, and so do the IPv6
	// loopback and wildcard, which are IPv4-compatible as well.
	assertTrue (!IPAddress("::169.254.169.254").isLinkLocal());
	assertTrue (!IPAddress("::10.0.0.1").isSiteLocal());
	assertTrue (!IPAddress("::127.0.0.1").isLoopback());
	assertTrue (IPAddress("::1").isLoopback());
	assertTrue (IPAddress("::").isWildcard());
}


void IPAddressTest::testRelationals()
{
	IPAddress ip1("192.168.1.120");
	IPAddress ip2(ip1);
	IPAddress ip3;
	IPAddress ip4("10.0.0.138");

	assertTrue (ip1 != ip4);
	assertTrue (ip1 == ip2);
	assertTrue (!(ip1 != ip2));
	assertTrue (!(ip1 == ip4));
	assertTrue (ip1 > ip4);
	assertTrue (ip1 >= ip4);
	assertTrue (ip4 < ip1);
	assertTrue (ip4 <= ip1);
	assertTrue (!(ip1 < ip4));
	assertTrue (!(ip1 <= ip4));
	assertTrue (!(ip4 > ip1));
	assertTrue (!(ip4 >= ip1));

	ip3 = ip1;
	assertTrue (ip1 == ip3);
	ip3 = ip4;
	assertTrue (ip1 != ip3);
	assertTrue (ip3 == ip4);
}


void IPAddressTest::testWildcard()
{
	IPAddress wildcard = IPAddress::wildcard();
	assertTrue (wildcard.isWildcard());
	assertTrue (wildcard.toString() == "0.0.0.0");
}


void IPAddressTest::testBroadcast()
{
	IPAddress broadcast = IPAddress::broadcast();
	assertTrue (broadcast.isBroadcast());
	assertTrue (broadcast.toString() == "255.255.255.255");
}


void IPAddressTest::testPrefixCons()
{
	IPAddress ia1(15, IPAddress::IPv4);
	assertTrue (ia1.toString() == "255.254.0.0");

	IPAddress ia2(62, IPAddress::IPv6);
	assertTrue (ia2.toString() == "ffff:ffff:ffff:fffc::");
}


void IPAddressTest::testPrefixLen()
{
	IPAddress ia1(15, IPAddress::IPv4);
	assertTrue (ia1.prefixLength() == 15);

	IPAddress ia2(16, IPAddress::IPv4);
	assertTrue (ia2.prefixLength() == 16);

	IPAddress ia3(23, IPAddress::IPv4);
	assertTrue (ia3.prefixLength() == 23);

	IPAddress ia4(24, IPAddress::IPv4);
	assertTrue (ia4.prefixLength() == 24);

	IPAddress ia5(25, IPAddress::IPv4);
	assertTrue (ia5.prefixLength() == 25);

	IPAddress ia6(62, IPAddress::IPv6);
	assertTrue (ia6.prefixLength() == 62);

	IPAddress ia7(63, IPAddress::IPv6);
	assertTrue (ia7.prefixLength() == 63);

	IPAddress ia8(64, IPAddress::IPv6);
	assertTrue (ia8.prefixLength() == 64);

	IPAddress ia9(65, IPAddress::IPv6);
	assertTrue (ia9.prefixLength() == 65);
}


void IPAddressTest::testOperators()
{
	IPAddress ip("10.0.0.51");
	IPAddress mask(24, IPAddress::IPv4);

	IPAddress net = ip & mask;
	assertTrue (net.toString() == "10.0.0.0");

	IPAddress host("0.0.0.51");
	assertTrue ((net | host) == ip);

	assertTrue ((~mask).toString() == "0.0.0.255");
}


void IPAddressTest::testRelationals6()
{
}


void IPAddressTest::testByteOrderMacros()
{
	Poco::UInt16 a16 = 0xDEAD;
	assertTrue (poco_ntoh_16(a16) == ntohs(a16));
	assertTrue (poco_hton_16(a16) == htons(a16));
	Poco::UInt32 a32 = 0xDEADBEEF;
	assertTrue (poco_ntoh_32(a32) == ntohl(a32));
	assertTrue (poco_hton_32(a32) == htonl(a32));
}


void IPAddressTest::testScoped()
{
	NetworkInterface::Map m = NetworkInterface::map(false, false);
	if (m.size() == 0)
	{
		std::cout << "No network interfaces found." << std::endl;
		return;
	}

	IPAddress ip;
	assertFalse (IPAddress::tryParse("fe80::1592:96a0:88bf:d2d7%xyzabc123", ip));

	for (const auto& entry: m)
	{
#if defined(_WIN32)
		unsigned scope = entry.second.index();
		assertTrue(IPAddress::tryParse(Poco::format("[fe80::1592:96a0:88bf:d2d7%%%u]", scope), ip));
		assertTrue(IPAddress::tryParse(Poco::format("fe80::1592:96a0:88bf:d2d7%%%u", scope), ip));
#else
		std::string scope = entry.second.adapterName();
		assertTrue (IPAddress::tryParse(Poco::format("[fe80::1592:96a0:88bf:d2d7%%%s]", scope), ip));
		assertTrue (IPAddress::tryParse(Poco::format("fe80::1592:96a0:88bf:d2d7%%%s", scope), ip));
#endif
	}
}


void IPAddressTest::testMoveNoexcept()
{
	static_assert(std::is_nothrow_move_constructible_v<IPAddress>);
	static_assert(std::is_nothrow_move_assignable_v<IPAddress>);
	static_assert(std::is_nothrow_copy_constructible_v<IPAddress>);
	static_assert(std::is_nothrow_copy_assignable_v<IPAddress>);
	static_assert(std::is_trivially_copyable_v<IPAddress>);

	IPAddress ia1("192.168.1.120");
	IPAddress ia2(std::move(ia1)); // NOLINT(performance-move-const-arg)
	assertTrue (ia2.toString() == "192.168.1.120");
	assertTrue (ia1.toString() == "192.168.1.120"); // NOLINT(bugprone-use-after-move)
	assertTrue (ia1 == ia2);

	IPAddress ia3;
	ia3 = std::move(ia2); // NOLINT(performance-move-const-arg)
	assertTrue (ia3.toString() == "192.168.1.120");
	assertTrue (ia2.toString() == "192.168.1.120"); // NOLINT(bugprone-use-after-move)

	ia1.mask(IPAddress("255.255.255.0")); // NOLINT(bugprone-use-after-move)
	assertTrue (ia1.toString() == "192.168.1.0");
	assertTrue (ia2.toString() == "192.168.1.120");

	IPAddress& self = ia3;
	ia3 = std::move(self); // NOLINT(performance-move-const-arg)
	assertTrue (ia3.toString() == "192.168.1.120");

	IPAddress ia6("fe80::e6ce:8fff:fe4a:edd0");
	IPAddress ia7(std::move(ia6)); // NOLINT(performance-move-const-arg)
	assertTrue (ia7.toString() == "fe80::e6ce:8fff:fe4a:edd0");
	assertTrue (ia6.toString() == "fe80::e6ce:8fff:fe4a:edd0"); // NOLINT(bugprone-use-after-move)
	assertTrue (ia6.family() == IPAddress::IPv6);

	IPAddress ia8;
	ia8 = std::move(ia7); // NOLINT(performance-move-const-arg)
	assertTrue (ia8.toString() == "fe80::e6ce:8fff:fe4a:edd0");
	assertTrue (ia7.toString() == "fe80::e6ce:8fff:fe4a:edd0"); // NOLINT(bugprone-use-after-move)
}


void IPAddressTest::testTryParseIntoScopedAddress()
{
	const IPAddress scoped6("fe80::e6ce:8fff:fe4a:edd0");
	IPAddress ip(scoped6.addr(), scoped6.length(), 3);
	assertTrue (ip.scope() == 3);

	assertTrue (IPAddress::tryParse("192.168.1.120", ip));
	assertTrue (ip == IPAddress("192.168.1.120"));
	assertTrue (ip.scope() == 0);
	assertTrue (ip.family() == IPAddress::IPv4);
}


void IPAddressTest::testMask()
{
	const IPAddress addr("192.168.1.120");
	IPAddress masked(addr);
	masked.mask(IPAddress("255.255.255.0"));
	assertTrue (masked.toString() == "192.168.1.0");
	assertTrue (addr.toString() == "192.168.1.120");

	masked = addr;
	masked.mask(IPAddress("255.255.255.0"), IPAddress("10.0.0.1"));
	assertTrue (masked.toString() == "192.168.1.1");
	assertTrue (addr.toString() == "192.168.1.120");

	IPAddress addr6("fe80::e6ce:8fff:fe4a:edd0");
	try
	{
		addr6.mask(IPAddress("255.255.255.0"));
		fail("IPv6 address - must throw");
	}
	catch (NotImplementedException&)
	{
	}
	assertTrue (addr6.toString() == "fe80::e6ce:8fff:fe4a:edd0");

	const IPAddress mask6("ffff:ffff::");
	try
	{
		masked.mask(mask6);
		fail("IPv6 mask - must throw");
	}
	catch (AssertionViolationException&)
	{
	}
	try
	{
		masked.mask(IPAddress("255.255.255.0"), mask6);
		fail("IPv6 set - must throw");
	}
	catch (AssertionViolationException&)
	{
	}
	assertTrue (masked.toString() == "192.168.1.1");
}


void IPAddressTest::testBinarySerialization()
{
	std::vector<IPAddress> addrs{IPAddress("192.168.1.120")};
#ifdef POCO_HAVE_IPv6
	addrs.emplace_back("fe80::e6ce:8fff:fe4a:edd0");
#endif
	for (const auto& addr: addrs)
	{
		std::stringstream sstr;
		Poco::BinaryWriter writer(sstr);
		writer << addr;
		writer.flush();
		Poco::BinaryReader reader(sstr);
		IPAddress ip;
		reader >> ip;
		assertTrue (ip == addr);
	}

	for (const Poco::UInt8 length: {static_cast<Poco::UInt8>(0), static_cast<Poco::UInt8>(5),
		static_cast<Poco::UInt8>(17), static_cast<Poco::UInt8>(255)})
	{
		std::stringstream sstr;
		Poco::BinaryWriter writer(sstr);
		writer << length;
		writer.writeRaw(std::string(length, 'x'));
		writer.flush();
		Poco::BinaryReader reader(sstr);
		IPAddress ip;
		try
		{
			reader >> ip;
			fail("invalid address length - must throw");
		}
		catch (InvalidArgumentException&)
		{
		}
	}
}


void IPAddressTest::setUp()
{
}


void IPAddressTest::tearDown()
{
}


CppUnit::Test* IPAddressTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("IPAddressTest");

	CppUnit_addTest(pSuite, IPAddressTest, testStringConv);
	CppUnit_addTest(pSuite, IPAddressTest, testStringConv6);
	CppUnit_addTest(pSuite, IPAddressTest, testStringConv6IPv4);
	CppUnit_addTest(pSuite, IPAddressTest, testParse);
	CppUnit_addTest(pSuite, IPAddressTest, testParseWithFamily);
	CppUnit_addTest(pSuite, IPAddressTest, testParseEmbeddedNul);
	CppUnit_addTest(pSuite, IPAddressTest, testClassification);
	CppUnit_addTest(pSuite, IPAddressTest, testMCClassification);
	CppUnit_addTest(pSuite, IPAddressTest, testClassification6);
	CppUnit_addTest(pSuite, IPAddressTest, testMCClassification6);
	CppUnit_addTest(pSuite, IPAddressTest, testIPv4MappedClassification);
	CppUnit_addTest(pSuite, IPAddressTest, testRelationals);
	CppUnit_addTest(pSuite, IPAddressTest, testRelationals6);
	CppUnit_addTest(pSuite, IPAddressTest, testWildcard);
	CppUnit_addTest(pSuite, IPAddressTest, testBroadcast);
	CppUnit_addTest(pSuite, IPAddressTest, testPrefixCons);
	CppUnit_addTest(pSuite, IPAddressTest, testPrefixLen);
	CppUnit_addTest(pSuite, IPAddressTest, testOperators);
	CppUnit_addTest(pSuite, IPAddressTest, testByteOrderMacros);
	CppUnit_addTest(pSuite, IPAddressTest, testScoped);
	CppUnit_addTest(pSuite, IPAddressTest, testMoveNoexcept);
	CppUnit_addTest(pSuite, IPAddressTest, testTryParseIntoScopedAddress);
	CppUnit_addTest(pSuite, IPAddressTest, testMask);
	CppUnit_addTest(pSuite, IPAddressTest, testBinarySerialization);

	return pSuite;
}
