//
// ICMPPacket.h
//
// Library: Net
// Package: ICMP
// Module:  ICMPPacket
//
// Definition of the ICMPPacket class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_ICMPPacket_INCLUDED
#define Net_ICMPPacket_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/ICMPPacketImpl.h"
#include <memory>


namespace Poco::Net {


class Net_API ICMPPacket
	/// This class is the ICMP packet abstraction.
{
public:
	explicit ICMPPacket(SocketAddress::Family family, int dataSize = 48);
		/// Creates an ICMPPacket of specified family.
		///
		/// Throws an InvalidArgumentException if dataSize is negative
		/// or larger than ICMPPacketImpl::MAX_PAYLOAD_SIZE.

	~ICMPPacket();
		/// Destroys the ICMPPacket.

	ICMPPacket(const ICMPPacket&) = delete;
	ICMPPacket& operator = (const ICMPPacket&) = delete;

	[[nodiscard]] const Poco::UInt8* packet();
		/// Returns raw ICMP packet. ICMP header and data are included in the returned packet.

	[[nodiscard]] int packetSize() const;
		/// Returns the total length of packet (header + data)

	[[nodiscard]] Poco::UInt16 sequence() const;
		/// Returns the most recent sequence number generated.

	void setDataSize(int dataSize);
		/// Sets data size.
		///
		/// Throws an InvalidArgumentException if dataSize is negative
		/// or larger than ICMPPacketImpl::MAX_PAYLOAD_SIZE.

	[[nodiscard]] int getDataSize() const;
		/// Returns data size.

	[[nodiscard]] int maxPacketSize() const;
		/// Returns the total length of packet (header + data)

	[[nodiscard]] struct timeval time(Poco::UInt8* buffer = nullptr, int length = 0) const;
		/// Returns current epoch time if either buffer or length are equal to zero.
		/// Otherwise, it extracts the time value from the supplied buffer and
		/// returns the extracted value.
		///
		/// Supplied buffer includes IP header, ICMP header and data.

	[[nodiscard]] bool validReplyID(Poco::UInt8* buffer, int length) const;
		/// Returns true if the buffer contains an echo reply whose id is recognized
		/// (equals the process id).
		///
		/// Supplied buffer includes IP header, ICMP header and data.

	[[nodiscard]] std::string errorDescription(Poco::UInt8* buffer, int length, int& type, int& code);
		/// Returns error description string.
		/// If supplied buffer contains an ICMP echo reply or echo request packet, an
		/// empty string is returned indicating the absence of error.
		/// If type and code of the error can be determined, they are
		/// assigned to the type and code respectively.
		///
		/// Supplied buffer includes IP header, ICMP header and data.

	[[nodiscard]] std::string typeDescription(int typeId);
		/// Returns the description of the packet type.

private:
	std::unique_ptr<ICMPPacketImpl> _pImpl;
};


} // namespace Poco::Net


#endif // Net_ICMPPacket_INCLUDED
