//
// SocketAddress.cpp
//
// Library: Net
// Package: NetCore
// Module:  SocketAddress
//
// Copyright (c) 2005-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/DNS.h"
#include "RequireNetwork.h"
#include "SocketAddressImpl.h"
#include "Poco/NumberFormatter.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/RegularExpression.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <system_error>
#include <utility>


using Poco::NumberFormatter;
using Poco::RegularExpression;
using Poco::UInt16;
using Poco::InvalidArgumentException;
#ifdef POCO_HAS_UNIX_SOCKET
using Poco::Net::Impl::LocalSocketAddressImpl;
#endif


namespace Poco::Net {


struct AFLT
{
	bool operator () (const IPAddress& a1, const IPAddress& a2)
	{
		return a1.af() < a2.af();
	}
};


//
// SocketAddress
//


SocketAddress::SocketAddress()
{
	init(IPAddress(), 0);
}


SocketAddress::SocketAddress(Family fam)
{
	init(IPAddress(fam), 0);
}


SocketAddress::SocketAddress(const IPAddress& hostAddress, Poco::UInt16 portNumber)
{
	init(hostAddress, portNumber);
}


SocketAddress::SocketAddress(Poco::UInt16 portNumber)
{
	init(IPAddress(), portNumber);
}


SocketAddress::SocketAddress(Family fam, Poco::UInt16 portNumber)
{
	init(IPAddress(fam), portNumber);
}


SocketAddress::SocketAddress(const std::string& hostAddress, Poco::UInt16 portNumber)
{
	init(hostAddress, portNumber);
}


SocketAddress::SocketAddress(Family fam, const std::string& hostAddress, Poco::UInt16 portNumber)
{
	init(fam, hostAddress, portNumber);
}


SocketAddress::SocketAddress(const std::string& hostAddress, const std::string& portNumber)
{
	init(hostAddress, resolveService(portNumber));
}


SocketAddress::SocketAddress(Family fam, const std::string& hostAddress, const std::string& portNumber)
{
	init(fam, hostAddress, resolveService(portNumber));
}


SocketAddress::SocketAddress(Family fam, const std::string& addr)
{
	init(fam, addr);
}


SocketAddress::SocketAddress(const std::string& hostAndPort)
{
	init(hostAndPort);
}


SocketAddress::SocketAddress(const SocketAddress& addr) noexcept = default;


SocketAddress::SocketAddress(const struct sockaddr* sockAddr, poco_socklen_t length)
{
	if (length == sizeof(struct sockaddr_in) && sockAddr->sa_family == AF_INET)
	{
		struct sockaddr_in sa{};
		std::memcpy(&sa, sockAddr, sizeof(sa));
		setIPv4(sa);
	}
	else if (length == sizeof(struct sockaddr_in6) && sockAddr->sa_family == AF_INET6)
	{
		struct sockaddr_in6 sa{};
		std::memcpy(&sa, sockAddr, sizeof(sa));
		setIPv6(sa);
	}
#if defined(POCO_HAS_UNIX_SOCKET)
	else if (length >= static_cast<poco_socklen_t>(offsetof(struct sockaddr_un, sun_path)) &&
		static_cast<std::size_t>(length) <= sizeof(struct sockaddr_un) &&
		sockAddr->sa_family == AF_UNIX)
		setLocal(Poco::makeAuto<LocalSocketAddressImpl>(sockAddr, length));
#endif
	else throw Poco::InvalidArgumentException("Invalid address length or family passed to SocketAddress()");
}


SocketAddress::~SocketAddress() = default;


bool SocketAddress::operator == (const SocketAddress& socketAddress) const
{
	if (family() != socketAddress.family()) return false;
#if defined(POCO_HAS_UNIX_SOCKET)
	if (family() == UNIX_LOCAL)
		return _pLocal->path() == socketAddress._pLocal->path();
#endif
	return host() == socketAddress.host() && port() == socketAddress.port();
}


bool SocketAddress::operator < (const SocketAddress& socketAddress) const
{
	if (family() < socketAddress.family()) return true;
	if (family() > socketAddress.family()) return false;
#if defined(POCO_HAS_UNIX_SOCKET)
	if (family() == UNIX_LOCAL) return _pLocal->path() < socketAddress._pLocal->path();
#endif
	if (host() < socketAddress.host()) return true;
	if (host() > socketAddress.host()) return false;
	return (port() < socketAddress.port());
}


SocketAddress& SocketAddress::operator = (const SocketAddress& socketAddress) noexcept = default;


IPAddress SocketAddress::host() const
{
	if (_family == IPv4)
		return IPAddress(&_addr.v4.sin_addr, sizeof(_addr.v4.sin_addr));
	else if (_family == IPv6)
		return IPAddress(&_addr.v6.sin6_addr, sizeof(_addr.v6.sin6_addr), _addr.v6.sin6_scope_id);
	else throw Poco::InvalidAccessException("local socket address does not have host IP address");
}


Poco::UInt16 SocketAddress::port() const
{
	if (_family == IPv4)
		return ntohs(_addr.v4.sin_port);
	else if (_family == IPv6)
		return ntohs(_addr.v6.sin6_port);
	else throw Poco::InvalidAccessException("local socket address does not have port number");
}


poco_socklen_t SocketAddress::length() const
{
#if defined(POCO_HAS_UNIX_SOCKET)
	if (_family == UNIX_LOCAL) return _pLocal->length();
#endif
	return static_cast<poco_socklen_t>(_family == IPv4 ? sizeof(_addr.v4) : sizeof(_addr.v6));
}


const struct sockaddr* SocketAddress::addr() const
{
#if defined(POCO_HAS_UNIX_SOCKET)
	if (_family == UNIX_LOCAL) return _pLocal->addr();
#endif
	return reinterpret_cast<const struct sockaddr*>(&_addr);
}


std::string SocketAddress::toString() const
{
#if defined(POCO_HAS_UNIX_SOCKET)
	if (_family == UNIX_LOCAL) return _pLocal->toString();
#endif
	std::string result;
	if (_family == IPv4)
	{
		result.append(host().toString());
	}
	else
	{
		result.append("[");
		result.append(host().toString());
		result.append("]");
	}
	result.append(":");
	NumberFormatter::append(result, port());
	return result;
}


void SocketAddress::init(const IPAddress& hostAddress, Poco::UInt16 portNumber)
{
	if (hostAddress.family() == IPAddress::IPv4)
	{
		struct sockaddr_in sa{};
		sa.sin_family = AF_INET;
		poco_set_sin_len(&sa);
		std::memcpy(&sa.sin_addr, hostAddress.addr(), sizeof(sa.sin_addr));
		sa.sin_port = htons(portNumber);
		setIPv4(sa);
	}
	else if (hostAddress.family() == IPAddress::IPv6)
	{
		struct sockaddr_in6 sa{};
		sa.sin6_family = AF_INET6;
		poco_set_sin6_len(&sa);
		std::memcpy(&sa.sin6_addr, hostAddress.addr(), sizeof(sa.sin6_addr));
		sa.sin6_port = htons(portNumber);
		sa.sin6_scope_id = hostAddress.scope();
		setIPv6(sa);
	}
	else throw Poco::NotImplementedException("unsupported IP address family");
}


void SocketAddress::init(const std::string& hostAddress, Poco::UInt16 portNumber)
{
	IPAddress ip;
	if (IPAddress::tryParse(hostAddress, ip))
	{
		init(ip, portNumber);
	}
	else
	{
		HostEntry he = DNS::hostByName(hostAddress);
		HostEntry::AddressList addresses = he.addresses();
		if (addresses.size() > 0)
		{
#if defined(POCO_SOCKETADDRESS_PREFER_IPv4)
			// if we get both IPv4 and IPv6 addresses, prefer IPv4
			std::stable_sort(addresses.begin(), addresses.end(), AFLT());
#endif
			init(addresses[0], portNumber);
		}
		else throw HostNotFoundException("No address found for host", hostAddress);
	}
}


void SocketAddress::init(Family fam, const std::string& hostAddress, Poco::UInt16 portNumber)
{
	IPAddress ip;
	if (IPAddress::tryParse(hostAddress, ip))
	{
		if (ip.family() != fam) throw AddressFamilyMismatchException(hostAddress);
		init(ip, portNumber);
	}
	else
	{
		HostEntry he = DNS::hostByName(hostAddress);
		HostEntry::AddressList addresses = he.addresses();
		if (addresses.size() > 0)
		{
			for (const auto& addr: addresses)
			{
				if (addr.family() == fam)
				{
					init(addr, portNumber);
					return;
				}
			}
			throw AddressFamilyMismatchException(hostAddress);
		}
		else throw HostNotFoundException("No address found for host", hostAddress);
	}
}


void SocketAddress::init(Family fam, const std::string& address)
{
#if defined(POCO_HAS_UNIX_SOCKET)
	if (fam == UNIX_LOCAL)
	{
		setLocal(Poco::makeAuto<LocalSocketAddressImpl>(address.c_str(), address.size()));
	}
	else
#endif
	{
		if (address.empty()) throw InvalidArgumentException("Empty address");

		std::string host;
		std::string port;
		std::string::const_iterator it  = address.begin();
		std::string::const_iterator end = address.end();

		if (*it == '[')
		{
			++it;
			while (it != end && *it != ']') host += *it++;
			if (it == end) throw InvalidArgumentException("Malformed IPv6 address");
			++it;
		}
		else
		{
			while (it != end && *it != ':') host += *it++;
		}
		if (it != end && *it == ':')
		{
			++it;
			while (it != end) port += *it++;
		}
		else throw InvalidArgumentException("Missing port number");
		init(fam, host, resolveService(port));
	}
}


bool SocketAddress::isUnixLocal(const std::string& hostAndPort)
{
#if defined(POCO_HAS_UNIX_SOCKET)
	#if defined(POCO_OS_FAMILY_WINDOWS)
		RegularExpression re(R"((?:[a-zA-Z]\:|\\\\[\w\s\.]+\\[\w\s\.$]+)\\(?:[\w\s\.]+\\)*[\w\s\.]*?$)");
		if (re.match(hostAndPort)) return true;
	#elif defined(POCO_OS_FAMILY_UNIX)
		if (hostAndPort.size() && (hostAndPort[0] == '/')) return true;
	#endif
#endif
	return false;
}


void SocketAddress::init(const std::string& hostAndPort)
{
	poco_assert (!hostAndPort.empty());

#if defined(POCO_HAS_UNIX_SOCKET)
	if (isUnixLocal(hostAndPort))
	{
		setLocal(Poco::makeAuto<LocalSocketAddressImpl>(hostAndPort.c_str(), hostAndPort.size()));
		return;
	}
#endif

	std::string host;
	std::string port;
	std::string::const_iterator it  = hostAndPort.begin();
	std::string::const_iterator end = hostAndPort.end();
	if (*it == '[')
	{
		++it;
		while (it != end && *it != ']') host += *it++;
		if (it == end) throw InvalidArgumentException("Malformed IPv6 address");
		++it;
	}
	else
	{
		while (it != end && *it != ':') host += *it++;
	}
	if (it != end && *it == ':')
	{
		++it;
		while (it != end) port += *it++;
	}
	else throw InvalidArgumentException("Missing port number");
	init(host, resolveService(port));
}


Poco::UInt16 SocketAddress::resolveService(const std::string& service)
{
	// A port number is decimal digits only: no sign, white space or thousands separator.
	unsigned port = 0;
	const char* const serviceEnd = service.data() + service.size();
	const auto [pEnd, error] = std::from_chars(service.data(), serviceEnd, port);
	if (error == std::errc() && pEnd == serviceEnd && port <= 0xFFFF)
	{
		return static_cast<UInt16>(port);
	}
	else
	{
#if defined(POCO_VXWORKS)
		throw ServiceNotFoundException(service);
#else
		requireNetwork();
		struct servent* se = getservbyname(service.c_str(), nullptr);
		if (se != nullptr)
			return ntohs(se->s_port);
		else
			throw ServiceNotFoundException(service);
#endif
	}
}


void SocketAddress::setIPv4(const struct sockaddr_in& addr) noexcept
{
	_pLocal.reset();
	_addr = Storage{};
	_addr.v4 = addr;
	_family = IPv4;
}


void SocketAddress::setIPv6(const struct sockaddr_in6& addr) noexcept
{
	_pLocal.reset();
	_addr = Storage{};
	_addr.v6 = addr;
	_family = IPv6;
}


#if defined(POCO_HAS_UNIX_SOCKET)
void SocketAddress::setLocal(Poco::AutoPtr<Impl::LocalSocketAddressImpl> pLocal) noexcept
{
	_pLocal = std::move(pLocal);
	_addr = Storage{};
	_family = UNIX_LOCAL;
}
#endif // POCO_HAS_UNIX_SOCKET


Poco::BinaryWriter& operator << (Poco::BinaryWriter& writer, const Poco::Net::SocketAddress& value)
{
	writer << value.host();
	writer << value.port();
	return writer;
}


Poco::BinaryReader& operator >> (Poco::BinaryReader& reader, Poco::Net::SocketAddress& value)
{
	Poco::Net::IPAddress host;
	reader >> host;
	Poco::UInt16 port;
	reader >> port;
	value = Poco::Net::SocketAddress(host, port);
	return reader;
}


std::ostream& operator << (std::ostream& ostr, const Poco::Net::SocketAddress& address)
{
	ostr << address.toString();
	return ostr;
}


} // namespace Poco::Net


