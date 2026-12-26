//
// ICMPPacketImpl.h
//
// Library: Net
// Package: ICMP
// Module:  ICMPPacketImpl
//
// Definition of the ICMPPacketImpl class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_ICMPPacketImpl_INCLUDED
#define Net_ICMPPacketImpl_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Net/Socket.h"
#include <memory>


namespace Poco::Net {


class Net_API ICMPPacketImpl
	/// This is the abstract class for ICMP packet implementations.
{
public:
	explicit ICMPPacketImpl(int dataSize = 48);
		/// Constructor. Creates an ICMPPacketImpl.
		///
		/// Throws an InvalidArgumentException if dataSize is negative
		/// or larger than MAX_PAYLOAD_SIZE.

	virtual ~ICMPPacketImpl();
		/// Destructor.

	ICMPPacketImpl(const ICMPPacketImpl&) = delete;
	ICMPPacketImpl& operator = (const ICMPPacketImpl&) = delete;

	[[nodiscard]] const Poco::UInt8* packet(bool init = true);
		/// Returns raw ICMP packet.
		/// ICMP header and data are included in the packet.
		/// If init is true, initPacket() is called.

	[[nodiscard]] virtual int packetSize() const = 0;
		/// Returns the total size of packet (ICMP header + data) in number of octets.
		/// Must be overridden.

	[[nodiscard]] virtual int maxPacketSize() const;
		/// Returns the maximum permitted size of packet in number of octets.

	[[nodiscard]] Poco::UInt16 sequence() const;
		/// Returns the most recent sequence number generated.

	void setDataSize(int dataSize);
		/// Sets data size.
		///
		/// Throws an InvalidArgumentException if dataSize is negative
		/// or larger than MAX_PAYLOAD_SIZE.

	[[nodiscard]] int getDataSize() const;
		/// Returns data size.

	[[nodiscard]] virtual struct timeval time(Poco::UInt8* buffer = nullptr, int length = 0) const = 0;
		/// Returns current epoch time if either argument is equal to zero.
		/// Otherwise, it extracts the time value from the supplied buffer.
		///
		/// Supplied buffer includes IP header, ICMP header and data.
		/// Must be overridden.

	[[nodiscard]] virtual bool validReplyID(unsigned char* buffer, int length) const = 0;
		/// Returns true if the buffer contains an echo reply whose id is recognized
		/// (i.e. equals the process id).
		///
		/// Supplied buffer includes IP header, ICMP header and data.
		/// Must be overridden.

	[[nodiscard]] virtual std::string errorDescription(Poco::UInt8* buffer, int length, int& type, int& code) = 0;
		/// Returns error description string.
		/// If supplied buffer contains an ICMP echo reply or echo request packet, an
		/// empty string is returned indicating the absence of error.
		/// If type and code of the error can be determined, they are
		/// assigned to the type and code respectively.
		///
		/// Supplied buffer includes IP header, ICMP header and data.
		/// Must be overridden.

	[[nodiscard]] virtual std::string typeDescription(int typeId) = 0;
		/// Returns the description of the packet type.
		/// Must be overridden.

	static constexpr Poco::UInt16 MAX_PACKET_SIZE  = 65535;
	static constexpr Poco::UInt16 MAX_PAYLOAD_SIZE = 65507;
		/// The largest data size: 65535 bytes less the IPv4 header (20 bytes)
		/// and the ICMP header (8 bytes).
	static constexpr Poco::UInt16 MAX_SEQ_VALUE    = 65535;

protected:
	Poco::UInt16 nextSequence();
		/// Increments sequence number and returns the new value.

	void resetSequence();
		/// Resets the sequence to zero.

	virtual void initPacket() = 0;
		/// (Re)assembles the packet.
		/// Must be overridden.

	[[nodiscard]] Poco::UInt16 checksum(Poco::UInt16 *addr, Poco::Int32 len);
		/// Calculates the checksum for supplied buffer.

private:
	Poco::UInt16 _seq = 0;
	std::unique_ptr<Poco::UInt8[]> _pPacket;
	int _dataSize;

};


//
// inlines
//
inline Poco::UInt16 ICMPPacketImpl::sequence() const
{
	return _seq;
}


inline Poco::UInt16 ICMPPacketImpl::nextSequence()
{
	return ++_seq;
}


inline void ICMPPacketImpl::resetSequence()
{
	_seq = 0;
}


inline int ICMPPacketImpl::maxPacketSize() const
{
	return MAX_PACKET_SIZE;
}


} // namespace Poco::Net


#endif // Net_ICMPPacketImpl_INCLUDED
