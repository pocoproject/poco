//
// SocketAddressTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SocketAddressTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Path.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Exception.h"
#include <cstddef>
#include <cstring>
#include <iostream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>


using Poco::Net::SocketAddress;
using Poco::Net::IPAddress;
using Poco::Net::InvalidAddressException;
using Poco::Net::HostNotFoundException;
using Poco::Net::ServiceNotFoundException;
using Poco::Net::NoAddressFoundException;
using Poco::Net::AddressFamilyMismatchException;
using Poco::Path;
using Poco::InvalidArgumentException;


namespace {


class InitSocketAddress: public SocketAddress
	/// Makes the protected init() functions callable.
{
public:
	using SocketAddress::SocketAddress;
	using SocketAddress::init;

	InitSocketAddress() = delete;
};


[[nodiscard]] std::vector<SocketAddress> testAddresses()
	/// Returns one address of each family the platform supports.
{
	std::vector<SocketAddress> addresses;
	addresses.emplace_back("192.168.1.100", 100);
	addresses.emplace_back("[fe80::e6ce:8fff:fe4a:edd0]:100");
#ifdef POCO_HAS_UNIX_SOCKET
	addresses.emplace_back(SocketAddress::UNIX_LOCAL, Path::tempHome() + "sock1");
#endif
	return addresses;
}


} // namespace


SocketAddressTest::SocketAddressTest(const std::string& name): CppUnit::TestCase(name)
{
}


SocketAddressTest::~SocketAddressTest() = default;


void SocketAddressTest::testSocketAddress()
{
	SocketAddress wild;
	assertTrue (wild.host().isWildcard());
	assertTrue (wild.port() == 0);

	SocketAddress sa01 = SocketAddress("192.168.1.100", 100);
	SocketAddress sa1(std::move(sa01)); // NOLINT(performance-move-const-arg)
	assertTrue (sa1.af() == AF_INET);
	assertTrue (sa1.family() == SocketAddress::IPv4);
	assertTrue (sa1.host().toString() == "192.168.1.100");
	assertTrue (sa1.port() == 100);
	assertTrue (sa1.toString() == "192.168.1.100:100");

	SocketAddress sa02 = SocketAddress("192.168.1.100", "100");
	SocketAddress sa2(std::move(sa02)); // NOLINT(performance-move-const-arg)
	assertTrue (sa2.host().toString() == "192.168.1.100");
	assertTrue (sa2.port() == 100);

	SocketAddress sa03 = SocketAddress("192.168.1.100", "ftp");
	SocketAddress sa3(std::move(sa03)); // NOLINT(performance-move-const-arg)
	assertTrue (sa3.host().toString() == "192.168.1.100");
	assertTrue (sa3.port() == 21);

	try
	{
		SocketAddress sa3("192.168.1.100", "f00bar");
		fail("bad service name - must throw");
	}
	catch (ServiceNotFoundException&)
	{
	}

	try
	{
		SocketAddress sa5(std::string("127.0.0.1\0junk", 14), 80);
		fail("host with embedded NUL - must throw");
	}
	catch (HostNotFoundException&)
	{
	}

	SocketAddress sa04 = SocketAddress("pocoproject.org", 80);
	SocketAddress sa4(std::move(sa04)); // NOLINT(performance-move-const-arg)
	assertTrue (sa4.host().toString() == "157.90.17.168");
	assertTrue (sa4.port() == 80);

	try
	{
		SocketAddress sa5("192.168.2.260", 80);
		fail("invalid address - must throw");
	}
	catch (HostNotFoundException&)
	{
	}
	catch (NoAddressFoundException&)
	{
	}

	try
	{
		SocketAddress sa6("192.168.2.120", "80000");
		fail("invalid port - must throw");
	}
	catch (ServiceNotFoundException&)
	{
	}

	SocketAddress sa07 = SocketAddress("192.168.2.120:88");
	SocketAddress sa7(std::move(sa07)); // NOLINT(performance-move-const-arg)
	assertTrue (sa7.host().toString() == "192.168.2.120");
	assertTrue (sa7.port() == 88);

	SocketAddress sa08 = SocketAddress("[192.168.2.120]:88");
	SocketAddress sa8(std::move(sa08)); // NOLINT(performance-move-const-arg)
	assertTrue (sa8.host().toString() == "192.168.2.120");
	assertTrue (sa8.port() == 88);

	try
	{
		SocketAddress sa9("[192.168.2.260]");
		fail("invalid address - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		SocketAddress sa9("[192.168.2.260:88");
		fail("invalid address - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	SocketAddress sa10("www6.pocoproject.org", 80);
	assertTrue (sa10.host().toString() == "54.93.62.90" || sa10.host().toString() == "2001:4801:7828:101:be76:4eff:fe10:1455");

	SocketAddress sa011 = SocketAddress(SocketAddress::IPv4, "www6.pocoproject.org", 80);
	SocketAddress sa11(std::move(sa011)); // NOLINT(performance-move-const-arg)
	assertTrue (sa11.host().toString() == "54.93.62.90");

	try
	{
		SocketAddress sa12(SocketAddress::IPv6, "www6.pocoproject.org", 80);
		assertTrue (sa12.host().toString() == "2001:4801:7828:101:be76:4eff:fe10:1455");
	}
	catch (AddressFamilyMismatchException&)
	{
		// may happen if no IPv6 address is configured on the system
	}
}


void SocketAddressTest::testSocketRelationals()
{
	SocketAddress sa1("192.168.1.100", 100);
	SocketAddress sa2("192.168.1.100:100");
	assertTrue (sa1 == sa2);

	SocketAddress sa3("192.168.1.101", "99");
	assertTrue (sa2 < sa3);

	SocketAddress sa4("192.168.1.101", "102");
	assertTrue (sa3 < sa4);
}


void SocketAddressTest::testPortNumberDigitsOnly()
{
	assertTrue (SocketAddress("127.0.0.1:80").port() == 80);
	assertTrue (SocketAddress("127.0.0.1:65535").port() == 65535);
	assertTrue (SocketAddress("127.0.0.1", "80").port() == 80);

	for (const char* hostAndPort: {"127.0.0.1:80 ", "127.0.0.1: 80", "127.0.0.1:8,0", "127.0.0.1:+80", "127.0.0.1:65536"})
	{
		try
		{
			SocketAddress sa(hostAndPort);
			failmsg(std::string("invalid port in ") + hostAndPort + " - must throw");
		}
		catch (ServiceNotFoundException&)
		{
		}
	}
}


void SocketAddressTest::testEmptyAddressWithFamily()
{
	try
	{
		SocketAddress sa(SocketAddress::IPv4, "");
		fail("empty IPv4 address - must throw");
	}
	catch (InvalidArgumentException& exc)
	{
		assertTrue (exc.message().starts_with("Empty address"));
	}

#ifdef POCO_HAVE_IPv6
	try
	{
		SocketAddress sa(SocketAddress::IPv6, "");
		fail("empty IPv6 address - must throw");
	}
	catch (InvalidArgumentException& exc)
	{
		assertTrue (exc.message().starts_with("Empty address"));
	}
#endif
}


void SocketAddressTest::testSocketAddress6()
{
	SocketAddress sa1("FE80::E6CE:8FFF:FE4A:EDD0", 100);
	assertTrue (sa1.af() == AF_INET6);
	assertTrue (sa1.family() == SocketAddress::IPv6);
	assertTrue (sa1.host().toString() == "fe80::e6ce:8fff:fe4a:edd0");
	assertTrue (sa1.port() == 100);
	assertTrue (sa1.toString() == "[fe80::e6ce:8fff:fe4a:edd0]:100");

	SocketAddress sa2("[FE80::E6CE:8FFF:FE4A:EDD0]:100");
	assertTrue (sa2.af() == AF_INET6);
	assertTrue (sa2.family() == SocketAddress::IPv6);
	assertTrue (sa2.host().toString() == "fe80::e6ce:8fff:fe4a:edd0");
	assertTrue (sa2.port() == 100);
	assertTrue (sa2.toString() == "[fe80::e6ce:8fff:fe4a:edd0]:100");

	// The IPv4 part of an IPv4-mapped or IPv4-compatible address starting
	// with a zero octet is kept, so the address reads back the same.
	for (const char* str: {"[::ffff:0.1.2.3]:100", "[::0.1.2.3]:100"})
	{
		SocketAddress sa(str);
		assertEqual (std::string(str), sa.toString());
		assertTrue (SocketAddress(sa.toString()) == sa);
	}
}


void SocketAddressTest::testSocketAddressUnixLocal()
{
#ifdef POCO_HAS_UNIX_SOCKET
	std::string name1 = Path::tempHome() + "sock1";
	SocketAddress sa1(SocketAddress::UNIX_LOCAL, name1);
	assertTrue (sa1.af() == AF_UNIX);
	assertTrue (sa1.family() == SocketAddress::UNIX_LOCAL);
	assertTrue (sa1.toString() == name1);

	std::string name2 = Path::tempHome() + "sock2";
	SocketAddress sa2(SocketAddress::UNIX_LOCAL, name2);
	assertTrue (sa1 != sa2);
	assertTrue (sa1 < sa2);

	SocketAddress sa3(SocketAddress::UNIX_LOCAL, name1);
	assertTrue (sa1 == sa3);
	assertTrue (!(sa1 < sa3));

	SocketAddress sa4(name1);
	assertTrue (sa1 == sa4);
	assertTrue (sa4.toString() == name1);

	SocketAddress longer(SocketAddress::UNIX_LOCAL, Path::tempHome() + "aa");
	SocketAddress shorter(SocketAddress::UNIX_LOCAL, Path::tempHome() + "b");
	assertTrue (longer < shorter);
	assertTrue (!(shorter < longer));

	try
	{
		SocketAddress invalid(SocketAddress::UNIX_LOCAL, Path::tempHome() + std::string("sock\0junk", 9));
		fail("pathname with embedded NUL - must throw");
	}
	catch (const InvalidArgumentException&)
	{
	}
#else
	std::cout << "[UNIX LOCAL SOCKET DISABLED]" << std::endl;
#endif
}


void SocketAddressTest::testMoveNoexcept()
{
	static_assert(std::is_nothrow_move_constructible_v<SocketAddress>);
	static_assert(std::is_nothrow_move_assignable_v<SocketAddress>);
	static_assert(std::is_nothrow_copy_constructible_v<SocketAddress>);
	static_assert(std::is_nothrow_copy_assignable_v<SocketAddress>);

	for (const SocketAddress& addr: testAddresses())
	{
		SocketAddress sa1(addr);
		SocketAddress sa2(std::move(sa1)); // NOLINT(performance-move-const-arg)
		assertTrue (sa2 == addr);
		assertTrue (sa1 == addr); // NOLINT(bugprone-use-after-move)
		assertTrue (sa1.toString() == addr.toString());

		SocketAddress sa3;
		sa3 = std::move(sa2); // NOLINT(performance-move-const-arg)
		assertTrue (sa3 == addr);
		assertTrue (sa2 == addr); // NOLINT(bugprone-use-after-move)
		assertTrue (sa2.toString() == addr.toString());

		SocketAddress& self = sa3;
		sa3 = std::move(self); // NOLINT(performance-move-const-arg)
		assertTrue (sa3 == addr);
	}
}


void SocketAddressTest::testCopyMoveAcrossFamilies()
{
	const std::vector<SocketAddress> addresses = testAddresses();
	for (const SocketAddress& from: addresses)
	{
		for (const SocketAddress& to: addresses)
		{
			SocketAddress copied(to);
			copied = from;
			assertTrue (copied == from);
			assertTrue (copied.toString() == from.toString());
			assertTrue (copied.length() == from.length());

			SocketAddress moved(to);
			SocketAddress source(from);
			moved = std::move(source); // NOLINT(performance-move-const-arg)
			assertTrue (moved == from);
			assertTrue (moved.af() == from.af());

			SocketAddress constructed(std::move(moved)); // NOLINT(performance-move-const-arg)
			assertTrue (constructed == from);

			const SocketAddress& self = copied;
			copied = self;
			assertTrue (copied == from);
		}
	}
}


void SocketAddressTest::testDefaultConstructed()
{
	const SocketAddress sa;
	assertTrue (sa.family() == SocketAddress::IPv4);
	assertTrue (sa.af() == AF_INET);
	assertTrue (sa.addr()->sa_family == AF_INET);
	assertTrue (sa.port() == 0);
	assertTrue (sa.host().isWildcard());
	assertTrue (sa.length() == sizeof(struct sockaddr_in));
}


void SocketAddressTest::testInitChangesFamily()
{
#ifdef POCO_HAS_UNIX_SOCKET
	const std::string name = Path::tempHome() + "sock1";
	InitSocketAddress sa(SocketAddress::UNIX_LOCAL, name);
	assertTrue (sa.family() == SocketAddress::UNIX_LOCAL);

	sa.init(IPAddress("192.168.1.100"), 100);
	assertTrue (sa.family() == SocketAddress::IPv4);
	assertTrue (sa.toString() == "192.168.1.100:100");
	assertTrue (sa.length() == sizeof(struct sockaddr_in));

	sa.init(SocketAddress::UNIX_LOCAL, name);
	assertTrue (sa.family() == SocketAddress::UNIX_LOCAL);
	assertTrue (sa.toString() == name);
	assertTrue (sa.length() == static_cast<poco_socklen_t>(offsetof(struct sockaddr_un, sun_path) + name.size() + 1));
#else
	std::cout << "[UNIX LOCAL SOCKET DISABLED]" << std::endl;
#endif
}


void SocketAddressTest::testEqualityAcrossFamilies()
{
	const std::vector<SocketAddress> addresses = testAddresses();
	for (std::size_t i = 0; i < addresses.size(); ++i)
	{
		for (std::size_t j = 0; j < addresses.size(); ++j)
		{
			assertTrue ((addresses[i] == addresses[j]) == (i == j));
			assertTrue ((addresses[i] != addresses[j]) == (i != j));
		}
	}
}


void SocketAddressTest::testUnixLocalFromNative()
{
#ifdef POCO_HAS_UNIX_SOCKET
	const std::string name = Path::tempHome() + "sock1";
	struct sockaddr_un native{};
	native.sun_family = AF_UNIX;
	assertTrue (name.size() < sizeof(native.sun_path));
	std::memcpy(native.sun_path, name.data(), name.size());
	const std::size_t length = offsetof(struct sockaddr_un, sun_path) + name.size() + 1;
	std::vector<char> buffer(length);
	std::memcpy(buffer.data(), &native, length);

	const SocketAddress sa(reinterpret_cast<const struct sockaddr*>(buffer.data()), static_cast<poco_socklen_t>(length));
	assertTrue (sa.family() == SocketAddress::UNIX_LOCAL);
	assertTrue (sa.toString() == name);
	assertTrue (sa == SocketAddress(SocketAddress::UNIX_LOCAL, name));
	assertTrue (sa.length() == static_cast<poco_socklen_t>(length));

	constexpr auto FULL_NATIVE_LENGTH = static_cast<poco_socklen_t>(sizeof(native));
	std::memset(native.sun_path + name.size() + 1, 'X', sizeof(native.sun_path) - name.size() - 1);
	const SocketAddress padded(reinterpret_cast<const struct sockaddr*>(&native), FULL_NATIVE_LENGTH);
	assertTrue (padded == sa);
	assertTrue (padded.length() == sa.length());

	native.sun_path[name.size()] = 'X';
	const SocketAddress unterminated(reinterpret_cast<const struct sockaddr*>(&native), static_cast<poco_socklen_t>(length - 1));
	assertTrue (unterminated == sa);
	assertTrue (unterminated.length() == sa.length());

	std::memset(native.sun_path, 'a', sizeof(native.sun_path));
	native.sun_path[0] = '/';
	const SocketAddress full(reinterpret_cast<const struct sockaddr*>(&native), FULL_NATIVE_LENGTH);
	assertTrue (full.length() == FULL_NATIVE_LENGTH);
	assertTrue (full.toString().size() == sizeof(native.sun_path));
	const SocketAddress prefix(SocketAddress::UNIX_LOCAL, std::string(native.sun_path, sizeof(native.sun_path) - 1));
	assertTrue (full != prefix);
	assertTrue (prefix < full);
	assertTrue (!(full < prefix));

	constexpr auto PATH_OFFSET = static_cast<poco_socklen_t>(offsetof(struct sockaddr_un, sun_path));
	struct sockaddr_un unnamedNative{};
	unnamedNative.sun_family = AF_UNIX;
	const auto* pUnnamed = reinterpret_cast<const struct sockaddr*>(&unnamedNative);
	const SocketAddress unnamed(pUnnamed, PATH_OFFSET);
	assertTrue (unnamed.length() == PATH_OFFSET);
	assertTrue (unnamed.toString().empty());
	assertTrue (unnamed != sa);
	assertTrue (unnamed < sa);
#if POCO_OS != POCO_OS_LINUX
	const SocketAddress paddedUnnamed(pUnnamed, static_cast<poco_socklen_t>(sizeof(unnamedNative)));
	assertTrue (paddedUnnamed.length() == PATH_OFFSET);
	assertTrue (paddedUnnamed == unnamed);
#endif

	for (poco_socklen_t truncatedLength = 0; truncatedLength < PATH_OFFSET; ++truncatedLength)
	{
		try
		{
			SocketAddress truncated(pUnnamed, truncatedLength);
			fail("truncated native UNIX socket address - must throw");
		}
		catch (const InvalidArgumentException&)
		{
		}
	}
	if constexpr (std::is_signed_v<poco_socklen_t>)
	{
		try
		{
			SocketAddress negative(pUnnamed, static_cast<poco_socklen_t>(-1));
			fail("negative native UNIX socket address length - must throw");
		}
		catch (const InvalidArgumentException&)
		{
		}
	}
#else
	std::cout << "[UNIX LOCAL SOCKET DISABLED]" << std::endl;
#endif
}


void SocketAddressTest::testUnixLocalAbstract()
{
#if defined(POCO_HAS_UNIX_SOCKET) && POCO_OS == POCO_OS_LINUX
	const std::string name("\0sock1", 6);
	const SocketAddress sa1(SocketAddress::UNIX_LOCAL, name);
	const SocketAddress sa2(SocketAddress::UNIX_LOCAL, std::string("\0sock2", 6));
	const SocketAddress same(SocketAddress::UNIX_LOCAL, name);
	assertTrue (sa1.length() == offsetof(struct sockaddr_un, sun_path) + name.size());
	assertTrue (sa1.length() < sizeof(struct sockaddr_un));
	assertTrue (sa1 == same);
	assertTrue (!(sa1 < same));
	assertTrue (sa1 != sa2);
	assertTrue (sa1 < sa2);
	assertTrue (!(sa2 < sa1));

	const SocketAddress shortName(SocketAddress::UNIX_LOCAL, std::string("\0sock", 5));
	const SocketAddress trailingNul(SocketAddress::UNIX_LOCAL, std::string("\0sock\0", 6));
	assertTrue (shortName != trailingNul);
	assertTrue (shortName < trailingNul);
	assertTrue (!(trailingNul < shortName));

	const SocketAddress embedded1(SocketAddress::UNIX_LOCAL, std::string("\0a\0b", 4));
	const SocketAddress embedded2(SocketAddress::UNIX_LOCAL, std::string("\0a\0c", 4));
	assertTrue (embedded1 != embedded2);
	assertTrue (embedded1 < embedded2);
	assertTrue (!(embedded2 < embedded1));

	struct sockaddr_un native{};
	native.sun_family = AF_UNIX;
	const SocketAddress unnamed(reinterpret_cast<const struct sockaddr*>(&native), offsetof(struct sockaddr_un, sun_path));
	const SocketAddress emptyAbstract(SocketAddress::UNIX_LOCAL, std::string("\0", 1));
	assertTrue (unnamed != emptyAbstract);
	assertTrue (unnamed < emptyAbstract);
	assertTrue (!(emptyAbstract < unnamed));
	const SocketAddress pathname(SocketAddress::UNIX_LOCAL, Path::tempHome() + "sock1");
	assertTrue (sa1 != pathname);
	assertTrue (sa1 < pathname);
	assertTrue (!(pathname < sa1));

	const SocketAddress roundTrip(trailingNul.addr(), trailingNul.length());
	assertTrue (roundTrip == trailingNul);
	assertTrue (roundTrip.length() == trailingNul.length());

	std::string maxName(sizeof(native.sun_path), 'a');
	maxName[0] = '\0';
	const SocketAddress maxAbstract(SocketAddress::UNIX_LOCAL, maxName);
	assertTrue (maxAbstract.length() == sizeof(native));
	assertTrue (maxAbstract == SocketAddress(maxAbstract.addr(), maxAbstract.length()));
#endif
}


void SocketAddressTest::testAddressLengthField()
{
#ifdef POCO_HAVE_SALEN
	std::vector<SocketAddress> addresses;
	addresses.emplace_back("192.168.1.100:100");
	addresses.emplace_back(IPAddress("192.168.1.100"), 100);
	addresses.emplace_back("[fe80::e6ce:8fff:fe4a:edd0]:100");
	addresses.emplace_back(IPAddress("fe80::e6ce:8fff:fe4a:edd0"), 100);
#if defined(POCO_HAS_UNIX_SOCKET)
	const std::string name = Path::tempHome() + "sock1";
	addresses.emplace_back(SocketAddress::UNIX_LOCAL, name);
	struct sockaddr_un native{};
	native.sun_family = AF_UNIX;
	assertTrue (name.size() < sizeof(native.sun_path));
	std::memcpy(native.sun_path, name.data(), name.size());
	const auto* pNative = reinterpret_cast<const struct sockaddr*>(&native);
	const auto length = static_cast<poco_socklen_t>(offsetof(struct sockaddr_un, sun_path) + name.size() + 1);
	addresses.emplace_back(pNative, length);
	native.sun_len = static_cast<unsigned char>(sizeof(native));
	addresses.emplace_back(pNative, static_cast<poco_socklen_t>(sizeof(native)));
	struct sockaddr_un unnamed{};
	unnamed.sun_family = AF_UNIX;
	addresses.emplace_back(reinterpret_cast<const struct sockaddr*>(&unnamed), static_cast<poco_socklen_t>(offsetof(struct sockaddr_un, sun_path)));
	addresses.emplace_back(reinterpret_cast<const struct sockaddr*>(&unnamed), static_cast<poco_socklen_t>(sizeof(unnamed)));
#endif
	for (const auto& sa: addresses)
	{
		assertTrue (sa.addr()->sa_len == sa.length());
	}
#endif
}


void SocketAddressTest::setUp()
{
}


void SocketAddressTest::tearDown()
{
}


CppUnit::Test* SocketAddressTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SocketAddressTest");

	CppUnit_addTest(pSuite, SocketAddressTest, testSocketAddress);
	CppUnit_addTest(pSuite, SocketAddressTest, testSocketRelationals);
	CppUnit_addTest(pSuite, SocketAddressTest, testPortNumberDigitsOnly);
	CppUnit_addTest(pSuite, SocketAddressTest, testEmptyAddressWithFamily);
	CppUnit_addTest(pSuite, SocketAddressTest, testSocketAddress6);
	CppUnit_addTest(pSuite, SocketAddressTest, testSocketAddressUnixLocal);
	CppUnit_addTest(pSuite, SocketAddressTest, testMoveNoexcept);
	CppUnit_addTest(pSuite, SocketAddressTest, testCopyMoveAcrossFamilies);
	CppUnit_addTest(pSuite, SocketAddressTest, testDefaultConstructed);
	CppUnit_addTest(pSuite, SocketAddressTest, testInitChangesFamily);
	CppUnit_addTest(pSuite, SocketAddressTest, testEqualityAcrossFamilies);
	CppUnit_addTest(pSuite, SocketAddressTest, testUnixLocalFromNative);
	CppUnit_addTest(pSuite, SocketAddressTest, testUnixLocalAbstract);
	CppUnit_addTest(pSuite, SocketAddressTest, testAddressLengthField);

	return pSuite;
}
