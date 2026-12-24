//
// RawSocket.cpp
//
// Library: Net
// Package: Sockets
// Module:  RawSocket
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/RawSocket.h"
#include "Poco/Net/RawSocketImpl.h"
#include <utility>


namespace Poco::Net {


RawSocket::RawSocket():
	Socket(new RawSocketImpl)
{
}


RawSocket::RawSocket(SocketAddress::Family family, int proto):
	Socket(new RawSocketImpl(family, proto))
{
}


RawSocket::RawSocket(const SocketAddress& address, bool reuseAddress):
	Socket(new RawSocketImpl(address.family()))
{
	bind(address, reuseAddress);
}


RawSocket::RawSocket(const Socket& socket): Socket(socket)
{
	checkImpl<RawSocketImpl>(*this);
}


RawSocket::RawSocket(Socket&& socket): Socket(moveChecked<RawSocketImpl>(std::move(socket)))
{
}


RawSocket::RawSocket(const RawSocket& socket) noexcept = default;


RawSocket::RawSocket(RawSocket&& socket) noexcept = default;


RawSocket::RawSocket(SocketImpl* pImpl): Socket(pImpl)
{
	checkImpl<RawSocketImpl>(*this);
}


RawSocket::~RawSocket() = default;


RawSocket& RawSocket::operator = (const Socket& socket)
{
	checkImpl<RawSocketImpl>(socket);
	Socket::operator = (socket);
	return *this;
}


RawSocket& RawSocket::operator = (Socket&& socket)
{
	checkImpl<RawSocketImpl>(socket);
	Socket::operator = (std::move(socket));
	return *this;
}


RawSocket& RawSocket::operator = (const RawSocket& socket) noexcept = default;


RawSocket& RawSocket::operator = (RawSocket&& socket) noexcept = default;


void RawSocket::connect(const SocketAddress& address)
{
	impl()->connect(address);
}


void RawSocket::bind(const SocketAddress& address, bool reuseAddress)
{
	impl()->bind(address, reuseAddress);
}


void RawSocket::bind(const SocketAddress& address, bool reuseAddress, bool reusePort)
{
	impl()->bind(address, reuseAddress, reusePort);
}


int RawSocket::sendBytes(const void* buffer, int length, int flags)
{
	return impl()->sendBytes(buffer, length, flags);
}


int RawSocket::receiveBytes(void* buffer, int length, int flags)
{
	return impl()->receiveBytes(buffer, length, flags);
}


int RawSocket::sendTo(const void* buffer, int length, const SocketAddress& address, int flags)
{
	return impl()->sendTo(buffer, length, address, flags);
}


int RawSocket::receiveFrom(void* buffer, int length, SocketAddress& address, int flags)
{
	return impl()->receiveFrom(buffer, length, address, flags);
}


} // namespace Poco::Net
