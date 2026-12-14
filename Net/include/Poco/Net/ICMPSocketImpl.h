//
// ICMPSocketImpl.h
//
// Library: Net
// Package: ICMP
// Module:  ICMPSocketImpl
//
// Definition of the ICMPSocketImpl class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_ICMPSocketImpl_INCLUDED
#define Net_ICMPSocketImpl_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/RawSocketImpl.h"
#include "Poco/Net/ICMPPacket.h"
#include "Poco/Timestamp.h"


namespace Poco::Net {


class Net_API ICMPSocketImpl: public RawSocketImpl
	/// This class implements an ICMP socket.
{
public:
	ICMPSocketImpl(SocketAddress::Family family, int dataSize, int ttl, int timeout);
		/// Creates an unconnected ICMP socket.
		///
		/// The socket will be created for the given address family.

	int sendTo(const void*, int, const SocketAddress& address, int flags = 0) override;
		/// Sends an ICMP request through the socket to the given address.
		///
		/// Returns the number of bytes sent.

	int receiveFrom(void*, int, SocketAddress& address, int flags = 0) override;
		/// Waits for the echo reply from the given address to a request of this process.
		/// Echo requests, echo replies to other processes and datagrams from other
		/// addresses are skipped.
		///
		/// Returns the time elapsed since the originating request was sent.
		///
		/// Throws an ICMPException for any other ICMP message from the address or an
		/// incomplete reply, an ICMPFragmentationException if the message is
		/// "fragmentation needed", and a TimeoutException if no reply arrives within
		/// the timeout.

	[[nodiscard]] int dataSize() const;
		/// Returns the data size in bytes.

	[[nodiscard]] int packetSize() const;
		/// Returns the packet size in bytes.

	[[nodiscard]] int ttl() const;
		/// Returns the Time-To-Live value.

	[[nodiscard]] int timeout() const;
		/// Returns the socket timeout value.

protected:
	~ICMPSocketImpl() override;

private:
	void checkFragmentation(const std::string& err, int type, int code);

	ICMPPacket _icmpPacket;
	int _ttl;
	int _timeout;
	Poco::Timestamp _sendTime;
};


//
// inlines
//

inline int ICMPSocketImpl::packetSize() const
{
	return _icmpPacket.packetSize();
}

inline int ICMPSocketImpl::dataSize() const
{
	return _icmpPacket.getDataSize();
}


inline int ICMPSocketImpl::ttl() const
{
	return _ttl;
}


inline int ICMPSocketImpl::timeout() const
{
	return _timeout;
}


} // namespace Poco::Net


#endif // Net_ICMPSocketImpl_INCLUDED
