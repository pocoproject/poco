//
// SocketAddressImpl.cpp
//
// Library: Net
// Package: NetCore
// Module:  SocketAddressImpl
//
// Copyright (c) 2005-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SocketAddressImpl.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <cstring>


namespace Poco::Net::Impl {


#if defined(POCO_HAS_UNIX_SOCKET)


LocalSocketAddressImpl::LocalSocketAddressImpl(const struct sockaddr* addr, poco_socklen_t length)
{
	std::memcpy(&_addr, addr, std::min<std::size_t>(length, sizeof(_addr)));
	_addr.sun_family = AF_UNIX;
}


LocalSocketAddressImpl::LocalSocketAddressImpl(const char* path, std::size_t length)
{
	poco_assert (length && length < sizeof(_addr.sun_path));

#if POCO_OS != POCO_OS_LINUX
	if (path[0] == 0)
		throw Poco::InvalidArgumentException("LocalSocketAddressImpl(): "
			"abstract sockets are only supported on Linux");
#endif

	poco_set_sun_len(&_addr, length + sizeof(struct sockaddr_un) - sizeof(_addr.sun_path) + 1);
	_addr.sun_family = AF_UNIX;
	std::memcpy(&_addr.sun_path, path, length);
}


std::string LocalSocketAddressImpl::toString() const
{
	return std::string(_addr.sun_path, ::strnlen(_addr.sun_path, sizeof(_addr.sun_path)));
}


#endif // POCO_HAS_UNIX_SOCKET


LocalSocketAddressImpl::~LocalSocketAddressImpl() = default;


} // namespace Poco::Net::Impl
