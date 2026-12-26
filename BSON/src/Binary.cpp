//
// Binary.cpp
//
// Library: BSON
// Package: BSON
// Module:  Binary
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Format.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Exception.h"
#include "Poco/MemoryStream.h"
#include "Poco/StreamCopier.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <sstream>

using namespace std::string_literals;


namespace Poco::BSON {


namespace {


constexpr std::size_t UUID_SIZE = 16;
// Ends of the RFC 4122 fields time_low, time_mid and time_hi_and_version.
constexpr std::size_t TIME_LOW_END = 4;
constexpr std::size_t TIME_MID_END = 6;
constexpr std::size_t TIME_HI_END = 8;


[[nodiscard]] unsigned char uuidSubtype(Binary::UUIDRepresentation representation)
{
	return static_cast<unsigned char>(representation == Binary::UUIDRepresentation::STANDARD ? Binary::SUBTYPE_UUID : Binary::SUBTYPE_UUID_OLD);
}


void reorderUUIDBytes(unsigned char* bytes, Binary::UUIDRepresentation representation)
	/// Converts between RFC 4122 byte order and the byte order of the given
	/// representation. Each conversion is its own inverse.
{
	switch (representation)
	{
	case Binary::UUIDRepresentation::JAVA_LEGACY:
		std::reverse(bytes, bytes + UUID_SIZE / 2);
		std::reverse(bytes + UUID_SIZE / 2, bytes + UUID_SIZE);
		break;
	case Binary::UUIDRepresentation::CSHARP_LEGACY:
		std::reverse(bytes, bytes + TIME_LOW_END);
		std::reverse(bytes + TIME_LOW_END, bytes + TIME_MID_END);
		std::reverse(bytes + TIME_MID_END, bytes + TIME_HI_END);
		break;
	case Binary::UUIDRepresentation::STANDARD:
	case Binary::UUIDRepresentation::PYTHON_LEGACY:
	default:
		break;
	}
}


} // namespace


std::string Impl::base64Of(const Buffer<unsigned char>& buffer)
{
	std::ostringstream oss;
	Base64Encoder encoder(oss);
	encoder.rdbuf()->setLineLength(0);
	MemoryInputStream mis(reinterpret_cast<const char*>(buffer.begin()), buffer.size());
	StreamCopier::copyStream(mis, encoder);
	encoder.close();
	return oss.str();
}


Binary::Binary():
	_buffer(0),
	_subtype(0)
{
}


Binary::Binary(Poco::Int32 size, unsigned char subtype):
	_buffer(size),
	_subtype(subtype)
{
}


Binary::Binary(const UUID& uuid):
	Binary(uuid, UUIDRepresentation::STANDARD)
{
}


Binary::Binary(const UUID& uuid, UUIDRepresentation representation):
	_buffer(UUID_SIZE),
	_subtype(uuidSubtype(representation))
{
	uuid.copyTo(reinterpret_cast<char*>(_buffer.begin()));
	reorderUUIDBytes(_buffer.begin(), representation);
}


Binary::Binary(const char* data, unsigned char subtype):
	_buffer(reinterpret_cast<const unsigned char*>(data), std::strlen(data)),
	_subtype(subtype)
{
}


Binary::Binary(const std::string& data, unsigned char subtype):
	_buffer(reinterpret_cast<const unsigned char*>(data.data()), data.size()),
	_subtype(subtype)
{
}


Binary::Binary(const void* data, Poco::Int32 size, unsigned char subtype):
	_buffer(reinterpret_cast<const unsigned char*>(data), size),
	_subtype(subtype)
{
}


Binary::~Binary() = default;


std::string Binary::toString(int) const
{
	// A UUID is written as "UUID(...)", not as Base64.
	if (_subtype == SUBTYPE_UUID && _buffer.size() == 16)
	{
		try
		{
			return R"("UUID()"s + uuid().toString() + ")\""s;
		}
		catch (...)
		{
			// Fall through to Base64 encoding if UUID extraction fails
		}
	}

	return '"' + Impl::base64Of(_buffer) + '"';
}


UUID Binary::uuid() const
{
	return uuid(UUIDRepresentation::STANDARD);
}


UUID Binary::uuid(UUIDRepresentation representation) const
{
	if (_subtype != uuidSubtype(representation) || _buffer.size() != UUID_SIZE)
		throw BadCastException("Invalid subtype");

	std::array<unsigned char, UUID_SIZE> bytes{};
	std::copy(_buffer.begin(), _buffer.end(), bytes.begin());
	reorderUUIDBytes(bytes.data(), representation);
	UUID uuid;
	uuid.copyFrom(reinterpret_cast<const char*>(bytes.data()));
	return uuid;
}


} // namespace Poco::BSON
