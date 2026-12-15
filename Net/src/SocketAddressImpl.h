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


namespace Poco::Net::Impl {


class LocalSocketAddressImpl: public Poco::RefCountedObject
	/// A UNIX domain socket address, shared by the copies of a SocketAddress.
	/// It does not change after construction.
{
public:
	LocalSocketAddressImpl() = delete;

#if defined(POCO_HAS_UNIX_SOCKET)
	LocalSocketAddressImpl(const struct sockaddr* addr, poco_socklen_t length);
		/// Copies length bytes of addr, at most sizeof(sockaddr_un); the family is AF_UNIX.

	LocalSocketAddressImpl(const char* path, std::size_t length);
		/// Creates the address of the socket file path, which has the given length.

	[[nodiscard]] poco_socklen_t length() const;
		/// Returns the length of the address: the path with its terminating
		/// null byte for a socket file, and the family with the name for an
		/// abstract address.
	[[nodiscard]] const struct sockaddr* addr() const;
	[[nodiscard]] std::string toString() const;
#endif

protected:
	~LocalSocketAddressImpl() override;

#if defined(POCO_HAS_UNIX_SOCKET)
private:
	struct sockaddr_un _addr{};
	poco_socklen_t _length{};
		/// The length of the part of _addr that holds the address. For an
		/// abstract address, the length is part of the name.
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
