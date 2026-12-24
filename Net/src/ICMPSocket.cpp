//
// ICMPSocket.cpp
//
// Library: Net
// Package: ICMP
// Module:  ICMPSocket
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/ICMPSocket.h"
#include "Poco/Net/ICMPSocketImpl.h"
#include "Poco/Net/ICMPPacketImpl.h"
#include "Poco/Exception.h"
#include "Poco/Net/NetException.h"
#include <algorithm>
#include <utility>


namespace Poco::Net {


ICMPSocket::ICMPSocket(IPAddress::Family family, int dataSize, int ttl, int timeout):
	Socket(new ICMPSocketImpl(family, dataSize, ttl, timeout))
{
}


ICMPSocket::ICMPSocket(const Socket& socket):
	Socket(socket)
{
	checkImpl<ICMPSocketImpl>(*this);
}


ICMPSocket::ICMPSocket(Socket&& socket):
	Socket(moveChecked<ICMPSocketImpl>(std::move(socket)))
{
}


ICMPSocket::ICMPSocket(const ICMPSocket& socket) noexcept = default;


ICMPSocket::ICMPSocket(ICMPSocket&& socket) noexcept = default;


ICMPSocket::ICMPSocket(SocketImpl* pImpl):
	Socket(pImpl)
{
	checkImpl<ICMPSocketImpl>(*this);
}


ICMPSocket::~ICMPSocket() = default;


ICMPSocket& ICMPSocket::operator = (const Socket& socket)
{
	checkImpl<ICMPSocketImpl>(socket);
	Socket::operator = (socket);
	return *this;
}


ICMPSocket& ICMPSocket::operator = (Socket&& socket)
{
	checkImpl<ICMPSocketImpl>(socket);
	Socket::operator = (std::move(socket));
	return *this;
}


ICMPSocket& ICMPSocket::operator = (const ICMPSocket& socket) noexcept = default;


ICMPSocket& ICMPSocket::operator = (ICMPSocket&& socket) noexcept = default;


int ICMPSocket::sendTo(const SocketAddress& address, int flags)
{
	return impl()->sendTo(nullptr, 0, address, flags);
}


int ICMPSocket::receiveFrom(SocketAddress& address, int flags)
{
	return impl()->receiveFrom(nullptr, 0, address, flags);
}


int ICMPSocket::dataSize() const
{
	return static_cast<ICMPSocketImpl*>(impl())->dataSize();
}


int ICMPSocket::packetSize() const
{
	return static_cast<ICMPSocketImpl*>(impl())->packetSize();
}


int ICMPSocket::ttl() const
{
	return static_cast<ICMPSocketImpl*>(impl())->ttl();
}


int ICMPSocket::timeout() const
{
	return static_cast<ICMPSocketImpl*>(impl())->timeout();
}


Poco::UInt16 ICMPSocket::mtu(const SocketAddress& address, Poco::UInt16 sz)
{
	if (address.family() != IPAddress::IPv4) return 0;

	// A larger data size does not fit into an IPv4 datagram.
	sz = std::min(sz, ICMPPacketImpl::MAX_PAYLOAD_SIZE);
	SocketAddress returnAddress(address);
	for (; sz >= 68 /*RFC791*/; --sz)
	{
		ICMPSocket icmpSocket(address.family(), sz);

#ifdef IP_DONTFRAGMENT
		icmpSocket.setOption(IPPROTO_IP, IP_DONTFRAGMENT, 1);
#elif defined(IP_MTU_DISCOVER)
		icmpSocket.setOption(IPPROTO_IP, IP_MTU_DISCOVER, IP_PMTUDISC_DO);
#elif defined(IP_DONTFRAG)
		icmpSocket.setOption(IPPROTO_IP, IP_DONTFRAG, 1);
#else
		throw NotImplementedException("ICMPSocket::mtu()");
#endif

		try
		{
			icmpSocket.sendTo(address);
			icmpSocket.receiveFrom(returnAddress);
			poco_assert_dbg (returnAddress == address);
			return sz;
		}
		catch (ICMPFragmentationException&)
		{
			// PMTU fragmentation, continue discovery
			continue;
		}
		catch (NetException& ex)
		{
			// local MTU limit, continue discovery
			if (ex.code() == POCO_EMSGSIZE)
				continue;
		}
		catch (Exception&)
		{
			return 0;
		}
	}
	return 0;
}


} // namespace Poco::Net
