//
// IPAddress.cpp
//
// Library: Net
// Package: NetCore
// Module:  IPAddress
//
// Copyright (c) 2005-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "IPAddressImpl.h"
#include "Poco/NumberFormatter.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/String.h"
#include "Poco/Format.h"
#include "Poco/Types.h"
#include "Poco/Exception.h"
#include <cstring>
#include <optional>


using Poco::NumberFormatter;
using Poco::BinaryReader;
using Poco::BinaryWriter;
using Poco::toLower;
using Poco::trim;
using Poco::UInt8;
using Poco::UInt16;
using Poco::UInt32;
using Poco::Net::Impl::IPv4AddressImpl;
#if defined(POCO_HAVE_IPv6)
using Poco::Net::Impl::IPv6AddressImpl;
#endif


namespace {


template <typename Function>
[[nodiscard]] auto callWithImpl(const Poco::Net::IPAddress& address, Function function)
	/// Calls function with an IPv4AddressImpl or IPv6AddressImpl that holds the address.
{
#if defined(POCO_HAVE_IPv6)
	if (address.family() == Poco::Net::IPAddress::IPv6)
		return function(IPv6AddressImpl(address.addr(), address.scope()));
#endif
	return function(IPv4AddressImpl(address.addr()));
}


#if defined(POCO_HAVE_IPv6)
[[nodiscard]] bool isUnspecifiedIPv6(const std::string& addr)
{
	// IPv6AddressImpl::parse() returns the all-zero address for unparsable text, too.
	// macOS inet_pton() ignores a scope suffix; scoped text is left to IPv6AddressImpl::parse().
	// inet_pton() stops at an embedded NUL.
	struct in6_addr ia{};
	return addr.find('%') == std::string::npos &&
		addr.find('\0') == std::string::npos &&
		inet_pton(AF_INET6, addr.c_str(), &ia) == 1 &&
		IPv6AddressImpl(&ia).isWildcard();
}
#endif


} // namespace


namespace Poco::Net {


IPAddress::IPAddress() = default;


IPAddress::IPAddress(Family family)
{
	if (family == IPv4)
		setIPv4(IPv4AddressImpl().addr());
#if defined(POCO_HAVE_IPv6)
	else if (family == IPv6)
		setIPv6(IPv6AddressImpl().addr(), 0);
#endif
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


IPAddress::IPAddress(const std::string& addr)
{
	IPv4AddressImpl empty4 = IPv4AddressImpl();
	if (addr.empty() || trim(addr) == "0.0.0.0")
	{
		setIPv4(empty4.addr());
		return;
	}

	if (const std::optional<IPv4AddressImpl> addr4 = IPv4AddressImpl::tryParse(addr); addr4.has_value())
	{
		setIPv4(addr4->addr());
		return;
	}

#if defined(POCO_HAVE_IPv6)
	IPv6AddressImpl addr6(IPv6AddressImpl::parse(addr));
	if (addr6 != IPv6AddressImpl() || isUnspecifiedIPv6(addr))
	{
		setIPv6(addr6.addr(), addr6.scope());
		return;
	}
#endif

	throw InvalidAddressException(addr);
}


IPAddress::IPAddress(const std::string& addr, Family family)
{
	if (family == IPv4)
	{
		IPv4AddressImpl addr4(IPv4AddressImpl::parse(addr));
		setIPv4(addr4.addr());
		return;
	}
#if defined(POCO_HAVE_IPv6)
	else if (family == IPv6)
	{
		IPv6AddressImpl addr6(IPv6AddressImpl::parse(addr));
		setIPv6(addr6.addr(), addr6.scope());
		return;
	}
#endif
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


IPAddress::IPAddress(const void* addr, poco_socklen_t length)
{
	if (length == sizeof(struct in_addr))
		setIPv4(addr);
#if defined(POCO_HAVE_IPv6)
	else if (length == sizeof(struct in6_addr))
		setIPv6(addr, 0);
#endif
	else throw Poco::InvalidArgumentException("Invalid address length passed to IPAddress()");
}


IPAddress::IPAddress(const void* addr, poco_socklen_t length, Poco::UInt32 scope)
{
	if (length == sizeof(struct in_addr))
		setIPv4(addr);
#if defined(POCO_HAVE_IPv6)
	else if (length == sizeof(struct in6_addr))
		setIPv6(addr, scope);
#endif
	else throw Poco::InvalidArgumentException("Invalid address length passed to IPAddress()");
}


IPAddress::IPAddress(unsigned prefix, Family family)
{
	if (family == IPv4)
	{
		if (prefix <= 32)
			setIPv4(IPv4AddressImpl(prefix).addr());
		else
			throw Poco::InvalidArgumentException("Invalid prefix length passed to IPAddress()");
	}
#if defined(POCO_HAVE_IPv6)
	else if (family == IPv6)
	{
		if (prefix <= 128)
			setIPv6(IPv6AddressImpl(prefix).addr(), 0);
		else
			throw Poco::InvalidArgumentException("Invalid prefix length passed to IPAddress()");
	}
#endif
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


#if defined(_WIN32)
IPAddress::IPAddress(const SOCKET_ADDRESS& socket_address)
{
	ADDRESS_FAMILY family = socket_address.lpSockaddr->sa_family;
	if (family == AF_INET)
		setIPv4(&reinterpret_cast<const struct sockaddr_in*>(socket_address.lpSockaddr)->sin_addr);
#if defined(POCO_HAVE_IPv6)
	else if (family == AF_INET6)
		setIPv6(&reinterpret_cast<const struct sockaddr_in6*>(socket_address.lpSockaddr)->sin6_addr,
			reinterpret_cast<const struct sockaddr_in6*>(socket_address.lpSockaddr)->sin6_scope_id);
#endif
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}
#endif


IPAddress::IPAddress(const struct sockaddr& sockaddr)
{
	unsigned short family = sockaddr.sa_family;
	if (family == AF_INET)
		setIPv4(&reinterpret_cast<const struct sockaddr_in*>(&sockaddr)->sin_addr);
#if defined(POCO_HAVE_IPv6)
	else if (family == AF_INET6)
		setIPv6(&reinterpret_cast<const struct sockaddr_in6*>(&sockaddr)->sin6_addr,
			reinterpret_cast<const struct sockaddr_in6*>(&sockaddr)->sin6_scope_id);
#endif
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


std::string IPAddress::toString() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.toString(); });
}


bool IPAddress::isWildcard() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isWildcard(); });
}


bool IPAddress::isBroadcast() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isBroadcast(); });
}


bool IPAddress::isLoopback() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isLoopback(); });
}


bool IPAddress::isMulticast() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isMulticast(); });
}


bool IPAddress::isUnicast() const
{
	return !isWildcard() && !isBroadcast() && !isMulticast();
}


bool IPAddress::isLinkLocal() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isLinkLocal(); });
}


bool IPAddress::isSiteLocal() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isSiteLocal(); });
}


bool IPAddress::isIPv4Compatible() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isIPv4Compatible(); });
}


bool IPAddress::isIPv4Mapped() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isIPv4Mapped(); });
}


bool IPAddress::isWellKnownMC() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isWellKnownMC(); });
}


bool IPAddress::isNodeLocalMC() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isNodeLocalMC(); });
}


bool IPAddress::isLinkLocalMC() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isLinkLocalMC(); });
}


bool IPAddress::isSiteLocalMC() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isSiteLocalMC(); });
}


bool IPAddress::isOrgLocalMC() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isOrgLocalMC(); });
}


bool IPAddress::isGlobalMC() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.isGlobalMC(); });
}


bool IPAddress::operator == (const IPAddress& a) const
{
	poco_socklen_t l1 = length();
	poco_socklen_t l2 = a.length();
	if (l1 == l2)
	{
#if defined(POCO_HAVE_IPv6)
		if ( scope() != a.scope() )
			return false;
#endif
		return std::memcmp(addr(), a.addr(), l1) == 0;
	}
	else return false;
}


bool IPAddress::operator != (const IPAddress& a) const
{
	return !(*this == a);
}


bool IPAddress::operator < (const IPAddress& a) const
{
	poco_socklen_t l1 = length();
	poco_socklen_t l2 = a.length();
	if (l1 == l2)
	{
#if defined(POCO_HAVE_IPv6)
		if ( scope() != a.scope() )
			return scope() < a.scope();
#endif
		return std::memcmp(addr(), a.addr(), l1) < 0;
	}
	else return l1 < l2;
}


bool IPAddress::operator <= (const IPAddress& a) const
{
	return !(a < *this);
}


bool IPAddress::operator > (const IPAddress& a) const
{
	return a < *this;
}


bool IPAddress::operator >= (const IPAddress& a) const
{
	return !(*this < a);
}


IPAddress IPAddress::operator & (const IPAddress& other) const
{
	if (family() == other.family())
	{
		if (family() == IPv4)
		{
			IPv4AddressImpl t(addr());
			IPv4AddressImpl o(other.addr());
			return IPAddress((t & o).addr(), sizeof(struct in_addr));
		}
#if defined(POCO_HAVE_IPv6)
		else if (family() == IPv6)
		{
			const IPv6AddressImpl t(addr(), scope());
			const IPv6AddressImpl o(other.addr(), other.scope());
			const IPv6AddressImpl r = t & o;
			return IPAddress(r.addr(), sizeof(struct in6_addr), r.scope());
		}
#endif
		else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
	}
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


IPAddress IPAddress::operator | (const IPAddress& other) const
{
	if (family() == other.family())
	{
		if (family() == IPv4)
		{
			IPv4AddressImpl t(addr());
			IPv4AddressImpl o(other.addr());
			return IPAddress((t | o).addr(), sizeof(struct in_addr));
		}
#if defined(POCO_HAVE_IPv6)
		else if (family() == IPv6)
		{
			const IPv6AddressImpl t(addr(), scope());
			const IPv6AddressImpl o(other.addr(), other.scope());
			const IPv6AddressImpl r = t | o;
			return IPAddress(r.addr(), sizeof(struct in6_addr), r.scope());
		}
#endif
		else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
	}
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


IPAddress IPAddress::operator ^ (const IPAddress& other) const
{
	if (family() == other.family())
	{
		if (family() == IPv4)
		{
			IPv4AddressImpl t(addr());
			IPv4AddressImpl o(other.addr());
			return IPAddress((t ^ o).addr(), sizeof(struct in_addr));
		}
#if defined(POCO_HAVE_IPv6)
		else if (family() == IPv6)
		{
			const IPv6AddressImpl t(addr(), scope());
			const IPv6AddressImpl o(other.addr(), other.scope());
			const IPv6AddressImpl r = t ^ o;
			return IPAddress(r.addr(), sizeof(struct in6_addr), r.scope());
		}
#endif
		else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
	}
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


IPAddress IPAddress::operator ~ () const
{
	if (family() == IPv4)
	{
		IPv4AddressImpl self(addr());
		return IPAddress((~self).addr(), sizeof(struct in_addr));
	}
#if defined(POCO_HAVE_IPv6)
	else if (family() == IPv6)
	{
		const IPv6AddressImpl self(addr(), scope());
		const IPv6AddressImpl r = ~self;
		return IPAddress(r.addr(), sizeof(struct in6_addr), r.scope());
	}
#endif
	else throw Poco::InvalidArgumentException("Invalid or unsupported address family passed to IPAddress()");
}


unsigned IPAddress::prefixLength() const
{
	return callWithImpl(*this, [](const auto& impl) { return impl.prefixLength(); });
}


IPAddress IPAddress::parse(const std::string& addr)
{
	return IPAddress(addr);
}


bool IPAddress::tryParse(const std::string& addr, IPAddress& result)
{
	const std::optional<IPv4AddressImpl> impl4 = IPv4AddressImpl::tryParse(addr);
	// CodeQL [cpp/auth-bypass]: IP address parsing, not authentication
	if (impl4.has_value() || trim(addr) == "0.0.0.0")
	{
		result.setIPv4(impl4.value_or(IPv4AddressImpl()).addr());
		return true;
	}
#if defined(POCO_HAVE_IPv6)
	IPv6AddressImpl impl6(IPv6AddressImpl::parse(addr));
	if (impl6 != IPv6AddressImpl() || isUnspecifiedIPv6(addr))
	{
		result.setIPv6(impl6.addr(), impl6.scope());
		return true;
	}
#endif
	return false;
}


void IPAddress::mask(const IPAddress& mask)
{
	IPAddress null;
	this->mask(mask, null);
}


void IPAddress::mask(const IPAddress& mask, const IPAddress& set)
{
	if (_family != IPv4)
		throw Poco::NotImplementedException("mask() is only supported for IPv4 addresses");
	poco_assert (mask.family() == IPv4 && set.family() == IPv4);

	struct in_addr ia = _addr.v4;
	ia.s_addr &= mask._addr.v4.s_addr;
	ia.s_addr |= set._addr.v4.s_addr & ~mask._addr.v4.s_addr;
	setIPv4(&ia);
}


void IPAddress::setIPv4(const void* addr) noexcept
{
	_addr = Storage{};
	std::memcpy(&_addr.v4, addr, sizeof(_addr.v4));
	_scope = 0;
	_family = IPv4;
}


#if defined(POCO_HAVE_IPv6)
void IPAddress::setIPv6(const void* addr, Poco::UInt32 scope) noexcept
{
	_addr = Storage{};
	std::memcpy(&_addr.v6, addr, sizeof(_addr.v6));
	_scope = scope;
	_family = IPv6;
}
#endif


IPAddress IPAddress::wildcard(Family family)
{
	return IPAddress(family);
}


IPAddress IPAddress::broadcast()
{
	struct in_addr ia;
	ia.s_addr = INADDR_NONE;
	return IPAddress(&ia, sizeof(ia));
}


IPAddress::RawIPv4 IPAddress::toV4Bytes() const
{
	if (family() != IPv4)
		throw Poco::InvalidAccessException(Poco::format("IPAddress::toV4Bytes(%d)", (int)family()));

	RawIPv4 bytes;
	std::memcpy(&bytes[0], addr(), IPv4Size);
	return bytes;
}


IPAddress::RawIPv6 IPAddress::toV6Bytes() const
{
	if (family() != IPv6)
		throw Poco::InvalidAccessException(Poco::format("IPAddress::toV6Bytes(%d)", (int)family()));

	RawIPv6 bytes;
	std::memcpy(&bytes[0], addr(), IPv6Size);
	return bytes;
}


std::vector<unsigned char> IPAddress::toBytes() const
{
	std::size_t sz = 0;
	std::vector<unsigned char> bytes;
	const void* ptr = nullptr;
	switch (family())
	{
		case IPv4:
			sz = sizeof(in_addr);
			ptr = addr();
			break;
#if defined(POCO_HAVE_IPv6)
		case IPv6:
			sz = sizeof(in6_addr);
			ptr = addr();
			break;
#endif
		default:
			throw Poco::IllegalStateException(Poco::format("IPAddress::toBytes(%d)", (int)family()));
	}
	bytes.resize(sz);
	std::memcpy(&bytes[0], ptr, sz);
	return bytes;
}


Poco::BinaryWriter& operator << (Poco::BinaryWriter& writer, const Poco::Net::IPAddress& value)
{
	writer << static_cast<Poco::UInt8>(value.length());
	writer.writeRaw(reinterpret_cast<const char*>(value.addr()), value.length());
	return writer;
}


Poco::BinaryReader& operator >> (Poco::BinaryReader& reader, Poco::Net::IPAddress& value)
{
	char buf[Poco::Net::IPAddress::MAX_ADDRESS_LENGTH];
	Poco::UInt8 length;
	reader >> length;
	if (length != sizeof(struct in_addr) && length != Poco::Net::IPAddress::MAX_ADDRESS_LENGTH)
		throw Poco::InvalidArgumentException("Invalid IP address length", Poco::NumberFormatter::format(length));
	reader.readRaw(buf, length);
	value = Poco::Net::IPAddress(buf, length);
	return reader;
}


std::ostream& operator << (std::ostream& ostr, const Poco::Net::IPAddress& addr)
{
	ostr << addr.toString();
	return ostr;
}


} // namespace Poco::Net

