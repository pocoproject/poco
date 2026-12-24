//
// ICMPSocket.h
//
// Library: Net
// Package: ICMP
// Module:  ICMPSocket
//
// Definition of the ICMPSocket class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_ICMPSocket_INCLUDED
#define Net_ICMPSocket_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/Socket.h"


namespace Poco::Net {


class Net_API ICMPSocket: public Socket
	/// This class provides an interface to an
	/// ICMP client socket.
{
public:
	explicit ICMPSocket(SocketAddress::Family family, int dataSize = 48, int ttl = 128, int timeout = 5000000);
		/// Creates an unconnected ICMP socket.
		///
		/// The socket will be created for the
		/// given address family.
		///
		/// Throws an InvalidArgumentException if dataSize is negative
		/// or larger than ICMPPacketImpl::MAX_PAYLOAD_SIZE.

	explicit ICMPSocket(const Socket& socket);
		/// Creates the ICMPSocket with the SocketImpl
		/// from another socket. The SocketImpl must be
		/// an ICMPSocketImpl, otherwise an InvalidArgumentException
		/// will be thrown.

	explicit ICMPSocket(Socket&& socket);
		/// Creates the ICMPSocket with the SocketImpl
		/// taken from another socket. The SocketImpl must be
		/// an ICMPSocketImpl, otherwise an InvalidArgumentException
		/// will be thrown and socket keeps its SocketImpl.

	ICMPSocket(const ICMPSocket& socket) noexcept;
		/// Creates the ICMPSocket with the SocketImpl
		/// from another socket.

	ICMPSocket(ICMPSocket&& socket) noexcept;
		/// Creates the ICMPSocket with the SocketImpl
		/// taken from another socket.

	~ICMPSocket() override;
		/// Destroys the ICMPSocket.

	ICMPSocket& operator = (const Socket& socket);
		/// Assignment operator.
		///
		/// Releases the socket's SocketImpl and
		/// attaches the SocketImpl from the other socket and
		/// increments the reference count of the SocketImpl.

	ICMPSocket& operator = (Socket&& socket);
		/// Move assignment from another socket.
		///
		/// The SocketImpl must be an ICMPSocketImpl, otherwise
		/// an InvalidArgumentException will be thrown and neither
		/// socket changes.

	ICMPSocket& operator = (const ICMPSocket& socket) noexcept;
		/// Assignment operator.

	ICMPSocket& operator = (ICMPSocket&& socket) noexcept;
		/// Move assignment.

	int sendTo(const SocketAddress& address, int flags = 0);
		/// Sends an ICMP request through
		/// the socket to the given address.
		///
		/// Returns the number of bytes sent.

	int receiveFrom(SocketAddress& address, int flags = 0);
		/// Waits for the echo reply from the given address to a
		/// request of this process. Echo requests, echo replies to
		/// other processes and datagrams from other addresses are
		/// skipped.
		///
		/// Returns the time elapsed since the originating
		/// request was sent.
		///
		/// Throws an ICMPException for any other ICMP message from
		/// the address or an incomplete reply, an
		/// ICMPFragmentationException if the message is
		/// "fragmentation needed", and a TimeoutException if no
		/// reply arrives within the timeout.

	[[nodiscard]] int dataSize() const;
		/// Returns the data size in bytes.

	[[nodiscard]] int packetSize() const;
		/// Returns the packet size in bytes.

	[[nodiscard]] int ttl() const;
		/// Returns the Time-To-Live value.

	[[nodiscard]] int timeout() const;
		/// Returns the socket timeout value.

	[[nodiscard]] static Poco::UInt16 mtu(const SocketAddress& address, Poco::UInt16 sz);
		/// Returns minimum payload path MTU size for the destination,
		/// or 0 if MTU can not be determined.

protected:
	explicit ICMPSocket(SocketImpl* pImpl);
		/// Creates the Socket and attaches the given SocketImpl.
		/// The socket takes ownership of the SocketImpl.
		///
		/// The SocketImpl must be an ICMPSocketImpl, otherwise
		/// an InvalidArgumentException will be thrown.
};


} // namespace Poco::Net


#endif // Net_ICMPSocket_INCLUDED
