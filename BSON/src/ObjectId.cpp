//
// ObjectId.cpp
//
// Library: BSON
// Package: BSON
// Module:  ObjectId
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/Format.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include <cstring>


namespace Poco::BSON {


ObjectId::ObjectId(const std::string& id)
{
	if (id.size() != 24)
		throw Poco::InvalidArgumentException("ObjectId string must be exactly 24 hexadecimal characters");

	const char* p = id.c_str();
	for (std::size_t i = 0; i < SIZE; ++i)
	{
		const int high = Impl::hexDigitValue(p[0]);
		const int low = Impl::hexDigitValue(p[1]);
		if (high < 0 || low < 0)
			throw Poco::InvalidArgumentException("ObjectId string contains invalid hexadecimal characters");
		_id[i] = static_cast<unsigned char>((high << 4) | low);
		p += 2;
	}
}


ObjectId::ObjectId(std::span<const unsigned char, SIZE> bytes) noexcept
{
	std::memcpy(_id, bytes.data(), sizeof(_id));
}


ObjectId::ObjectId(const ObjectId& copy) noexcept
{
	std::memcpy(_id, copy._id, sizeof(_id));
}


ObjectId::ObjectId(ObjectId&& other) noexcept
{
	std::memcpy(_id, other._id, sizeof(_id));
}


ObjectId& ObjectId::operator=(const ObjectId& copy) noexcept
{
	if (this != &copy)
	{
		std::memcpy(_id, copy._id, sizeof(_id));
	}
	return *this;
}


ObjectId& ObjectId::operator=(ObjectId&& other) noexcept
{
	if (this != &other)
	{
		std::memcpy(_id, other._id, sizeof(_id));
	}
	return *this;
}


ObjectId::~ObjectId() = default;


std::string ObjectId::toString(const std::string& fmt) const
{
	std::string s;
	s.reserve(24);  // Pre-allocate for 12 bytes * 2 hex chars

	for (std::size_t i = 0; i < SIZE; ++i)
	{
		s += format(fmt, static_cast<unsigned int>(_id[i]));
	}
	return s;
}


} // namespace Poco::BSON
