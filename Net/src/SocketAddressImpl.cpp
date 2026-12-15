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
	_length = static_cast<poco_socklen_t>(std::min<std::size_t>(length, sizeof(_addr)));
	std::memcpy(&_addr, addr, _length);
	_addr.sun_family = AF_UNIX;
	if (_addr.sun_path[0] != 0)
	{
		// The name of a socket file address ends with a null byte, so its
		// length follows from the name. A caller that passes the length of the
		// whole structure, as getsockname() and accept() report it on some
		// platforms, gets the same address as one created from the path.
		const void* end = std::memchr(_addr.sun_path, 0, sizeof(_addr.sun_path));
		const std::size_t pathLength = end ?
			static_cast<const char*>(end) - _addr.sun_path : sizeof(_addr.sun_path) - 1;
		_length = static_cast<poco_socklen_t>(pathLength + 1 + sizeof(struct sockaddr_un) - sizeof(_addr.sun_path));
	}
}


LocalSocketAddressImpl::LocalSocketAddressImpl(const char* path, std::size_t length)
{
	poco_assert (length && length < sizeof(_addr.sun_path));

#if POCO_OS != POCO_OS_LINUX
	if (path[0] == 0)
		throw Poco::InvalidArgumentException("LocalSocketAddressImpl(): "
			"abstract sockets are only supported on Linux");
#endif

	// The path of an abstract address starts with a null byte and has no
	// terminating null byte, so the length of the address is part of its name.
	const std::size_t pathLength = path[0] == 0 ? length : length + 1;
	_length = static_cast<poco_socklen_t>(pathLength + sizeof(struct sockaddr_un) - sizeof(_addr.sun_path));
	poco_set_sun_len(&_addr, _length);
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
