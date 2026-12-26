//
// ICMPPacketImpl.cpp
//
// Library: Net
// Package: ICMP
// Module:  ICMPPacketImpl
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/ICMPPacketImpl.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/NumberFormatter.h"
#include <memory>
#include <sstream>


using Poco::InvalidArgumentException;
using Poco::Timestamp;
using Poco::Timespan;
using Poco::NumberFormatter;
using Poco::UInt8;
using Poco::UInt16;
using Poco::Int32;


namespace Poco::Net {


namespace {


void checkDataSize(int dataSize)
{
	if (dataSize < 0 || dataSize > ICMPPacketImpl::MAX_PAYLOAD_SIZE)
	{
		throw InvalidArgumentException(
			"ICMP data size must be between 0 and " + NumberFormatter::format(ICMPPacketImpl::MAX_PAYLOAD_SIZE),
			NumberFormatter::format(dataSize));
	}
}


} // namespace


ICMPPacketImpl::ICMPPacketImpl(int dataSize):
	_pPacket(std::make_unique<UInt8[]>(MAX_PACKET_SIZE)),
	_dataSize(dataSize)
{
	checkDataSize(dataSize);
}


ICMPPacketImpl::~ICMPPacketImpl() = default;


void ICMPPacketImpl::setDataSize(int dataSize)
{
	checkDataSize(dataSize);
	_dataSize = dataSize;
	initPacket();
}


int ICMPPacketImpl::getDataSize() const
{
	return _dataSize;
}


const Poco::UInt8* ICMPPacketImpl::packet(bool init)
{
	if (init) initPacket();
	return _pPacket.get();
}


unsigned short ICMPPacketImpl::checksum(UInt16 *addr, Int32 len)
{
	Int32 nleft = len;
	UInt16* w   = addr;
	UInt16 answer;
	Int32 sum = 0;

	while (nleft > 1)
	{
		sum   += *w++;
		nleft -= sizeof(UInt16);
	}

	if (nleft == 1)
	{
		UInt16 u = 0;
		*reinterpret_cast<UInt8*>(&u) = *reinterpret_cast<UInt8*>(w);
		sum += u;
	}

	sum = (sum >> 16) + (sum & 0xffff);
	sum += (sum >> 16);
	answer = ~sum;
	return answer;
}


} // namespace Poco::Net
