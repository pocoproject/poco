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
#include <cstddef>
#include <cstring>


namespace Poco::Net::Impl {


#if defined(POCO_HAS_UNIX_SOCKET)


LocalSocketAddressImpl::LocalSocketAddressImpl(const struct sockaddr* addr, poco_socklen_t length)
{
	constexpr std::size_t PATH_OFFSET = offsetof(struct sockaddr_un, sun_path);
	poco_assert (length >= static_cast<poco_socklen_t>(PATH_OFFSET) && static_cast<std::size_t>(length) <= sizeof(_addr));
	const auto* pSrcPath = reinterpret_cast<const char*>(addr) + PATH_OFFSET;
	const std::size_t rawPathLen = static_cast<std::size_t>(length) - PATH_OFFSET;
	std::size_t copyLen = 0;
	std::size_t storedPathLen = 0;
	if (rawPathLen > 0)
	{
		if (pSrcPath[0] != '\0')
		{
			const auto* pEnd = static_cast<const char*>(std::memchr(pSrcPath, '\0', rawPathLen));
			copyLen = pEnd != nullptr ? static_cast<std::size_t>(pEnd - pSrcPath) : rawPathLen;
			storedPathLen = copyLen < sizeof(_addr.sun_path) ? copyLen + 1 : copyLen;
		}
#if POCO_OS == POCO_OS_LINUX
		else
		{
			copyLen = rawPathLen;
			storedPathLen = rawPathLen;
		}
#else
		// Unnamed sockets can have a zero-padded sun_path on other platforms.
#endif
	}
	_length = static_cast<poco_socklen_t>(PATH_OFFSET + storedPathLen);
	poco_set_sun_len(&_addr, static_cast<unsigned char>(_length));
	_addr.sun_family = AF_UNIX;
	if (copyLen > 0) std::memcpy(_addr.sun_path, pSrcPath, copyLen);
}


LocalSocketAddressImpl::LocalSocketAddressImpl(const char* path, std::size_t length)
{
	poco_assert (length > 0);
	const bool isAbstract = path[0] == '\0';
	poco_assert (isAbstract ? length <= sizeof(_addr.sun_path) : length < sizeof(_addr.sun_path));

#if POCO_OS != POCO_OS_LINUX
	if (isAbstract)
		throw Poco::InvalidArgumentException("LocalSocketAddressImpl(): "
			"abstract sockets are only supported on Linux");
#endif

	if (!isAbstract && std::memchr(path, '\0', length) != nullptr)
		throw Poco::InvalidArgumentException("LocalSocketAddressImpl(): path contains an embedded NUL character");

	constexpr std::size_t PATH_OFFSET = offsetof(struct sockaddr_un, sun_path);
	const std::size_t storedPathLen = isAbstract ? length : length + 1;
	_length = static_cast<poco_socklen_t>(PATH_OFFSET + storedPathLen);
	poco_set_sun_len(&_addr, static_cast<unsigned char>(_length));
	_addr.sun_family = AF_UNIX;
	std::memcpy(_addr.sun_path, path, length);
}


std::string_view LocalSocketAddressImpl::path() const
{
	constexpr std::size_t PATH_OFFSET = offsetof(struct sockaddr_un, sun_path);
	const std::size_t rawLen = static_cast<std::size_t>(_length) - PATH_OFFSET;
	if (rawLen > 0 && _addr.sun_path[0] != '\0' && _addr.sun_path[rawLen - 1] == '\0')
		return std::string_view(_addr.sun_path, rawLen - 1);
	return std::string_view(_addr.sun_path, rawLen);
}


std::string LocalSocketAddressImpl::toString() const
{
	return std::string(_addr.sun_path, ::strnlen(_addr.sun_path, sizeof(_addr.sun_path)));
}


#endif // POCO_HAS_UNIX_SOCKET


LocalSocketAddressImpl::~LocalSocketAddressImpl() = default;


} // namespace Poco::Net::Impl
