//
// SocketAddressImpl.h
//
// Library: Net
// Package: NetCore
// Module:  SocketAddressImpl
//
// Definition of the LocalSocketAddressImpl class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_SocketAddressImpl_INCLUDED
#define Net_SocketAddressImpl_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/RefCountedObject.h"
#include <cstddef>
#include <string>
#include <string_view>


namespace Poco::Net::Impl {


class LocalSocketAddressImpl: public Poco::RefCountedObject
	/// A UNIX domain socket address, shared by the copies of a SocketAddress.
	/// It does not change after construction.
{
public:
	LocalSocketAddressImpl() = delete;

#if defined(POCO_HAS_UNIX_SOCKET)
	LocalSocketAddressImpl(const struct sockaddr* addr, poco_socklen_t length);
		/// Creates a local socket address from a native address of the given length.
		/// Pathname addresses are normalized to include a terminator if there is room.

	LocalSocketAddressImpl(const char* path, std::size_t length);
		/// Creates a pathname or Linux abstract socket address of the given path length.

	[[nodiscard]] poco_socklen_t length() const;
		/// Returns the canonical native address length.

	[[nodiscard]] const struct sockaddr* addr() const;
		/// Returns the native address.

	[[nodiscard]] std::string_view path() const;
		/// Returns the pathname without its terminator, or all abstract name bytes.

	[[nodiscard]] std::string toString() const;
		/// Returns the path up to the first NUL character.
#endif

protected:
	~LocalSocketAddressImpl() override;

#if defined(POCO_HAS_UNIX_SOCKET)
private:
	struct sockaddr_un _addr{};
	poco_socklen_t _length{};
#endif
};


#if defined(POCO_HAS_UNIX_SOCKET)


//
// inlines
//

inline poco_socklen_t LocalSocketAddressImpl::length() const
{
	return _length;
}


inline const struct sockaddr* LocalSocketAddressImpl::addr() const
{
	return reinterpret_cast<const struct sockaddr*>(&_addr);
}


#endif // POCO_HAS_UNIX_SOCKET


} // namespace Poco::Net::Impl


#endif // Net_SocketAddressImpl_INCLUDED
