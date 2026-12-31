//
// IPAddressImpl.h
//
// Library: Net
// Package: NetCore
// Module:  IPAddressImpl
//
// Definition of the IPv4AddressImpl and IPv6AddressImpl classes.
//
// Copyright (c) 2005-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_IPAddressImpl_INCLUDED
#define Net_IPAddressImpl_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/SocketDefs.h"
#include <optional>
#include <string>


namespace Poco::Net::Impl {


//
// IPv4AddressImpl
//

class IPv4AddressImpl
{
public:
	IPv4AddressImpl();
	explicit IPv4AddressImpl(const void* addr);
	explicit IPv4AddressImpl(unsigned prefix);
	[[nodiscard]] std::string toString() const;
	[[nodiscard]] const void* addr() const;
	[[nodiscard]] unsigned int prefixLength() const;
	[[nodiscard]] bool isWildcard() const;
	[[nodiscard]] bool isBroadcast() const;
	[[nodiscard]] bool isLoopback() const;
	[[nodiscard]] bool isMulticast() const;
	[[nodiscard]] bool isLinkLocal() const;
	[[nodiscard]] bool isSiteLocal() const;
	[[nodiscard]] bool isIPv4Compatible() const;
	[[nodiscard]] bool isIPv4Mapped() const;
	[[nodiscard]] bool isWellKnownMC() const;
	[[nodiscard]] bool isNodeLocalMC() const;
	[[nodiscard]] bool isLinkLocalMC() const;
	[[nodiscard]] bool isSiteLocalMC() const;
	[[nodiscard]] bool isOrgLocalMC() const;
	[[nodiscard]] bool isGlobalMC() const;
	[[nodiscard]] static IPv4AddressImpl parse(const std::string& addr);
	[[nodiscard]] static std::optional<IPv4AddressImpl> tryParse(const std::string& addr);
		/// Returns the address, or an empty optional if the system's parser
		/// rejects the text. Unlike parse(), it tells 0.0.0.0 apart from an error.
	[[nodiscard]] IPv4AddressImpl operator & (const IPv4AddressImpl& addr) const;
	[[nodiscard]] IPv4AddressImpl operator | (const IPv4AddressImpl& addr) const;
	[[nodiscard]] IPv4AddressImpl operator ^ (const IPv4AddressImpl& addr) const;
	[[nodiscard]] IPv4AddressImpl operator ~ () const;

private:
	struct in_addr _addr;
};


//
// IPv6AddressImpl
//

class IPv6AddressImpl
{
public:
	IPv6AddressImpl();
	explicit IPv6AddressImpl(const void* addr);
	IPv6AddressImpl(const void* addr, Poco::UInt32 scope);
	explicit IPv6AddressImpl(unsigned prefix);
	[[nodiscard]] std::string toString() const;
	[[nodiscard]] const void* addr() const;
	[[nodiscard]] unsigned int prefixLength() const;
	[[nodiscard]] Poco::UInt32 scope() const;
	[[nodiscard]] bool isWildcard() const;
	[[nodiscard]] bool isBroadcast() const;
	[[nodiscard]] bool isLoopback() const;
	[[nodiscard]] bool isMulticast() const;
	[[nodiscard]] bool isLinkLocal() const;
	[[nodiscard]] bool isSiteLocal() const;
	[[nodiscard]] bool isIPv4Compatible() const;
	[[nodiscard]] bool isIPv4Mapped() const;
	[[nodiscard]] bool isWellKnownMC() const;
	[[nodiscard]] bool isNodeLocalMC() const;
	[[nodiscard]] bool isLinkLocalMC() const;
	[[nodiscard]] bool isSiteLocalMC() const;
	[[nodiscard]] bool isOrgLocalMC() const;
	[[nodiscard]] bool isGlobalMC() const;
	[[nodiscard]] static IPv6AddressImpl parse(const std::string& addr);
	[[nodiscard]] IPv6AddressImpl operator & (const IPv6AddressImpl& addr) const;
	[[nodiscard]] IPv6AddressImpl operator | (const IPv6AddressImpl& addr) const;
	[[nodiscard]] IPv6AddressImpl operator ^ (const IPv6AddressImpl& addr) const;
	[[nodiscard]] IPv6AddressImpl operator ~ () const;
	[[nodiscard]] bool operator == (const IPv6AddressImpl& addr) const;
	[[nodiscard]] bool operator != (const IPv6AddressImpl& addr) const;

private:
	[[nodiscard]] IPv4AddressImpl mappedIPv4() const;
		/// Returns the IPv4 address that this IPv4-mapped address carries.
		/// Only to be called on an address for which isIPv4Mapped() is true.

	struct in6_addr _addr;
	unsigned int    _scope;
};


} // namespace Poco::Net::Impl


#endif // Net_IPAddressImpl_INCLUDED
