//
// Format.cpp
//
// Library: BSON
// Package: BSON
// Module:  Format
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Format.h"
#include "Poco/Exception.h"
#include <string>


namespace Poco::BSON {


void Impl::throwTimestampOutOfRange()
{
	throw Poco::RangeException("BSON timestamp must be between 1970-01-01T00:00:00Z and 2106-02-07T06:28:15Z");
}


void Impl::throwTooLarge(std::size_t size)
{
	throw Poco::RangeException("BSON size of " + std::to_string(size) + " bytes exceeds the maximum of " +
		std::to_string(MAX_SIZE) + " bytes");
}


void Impl::throwNullCharacterInRegex()
{
	throw Poco::InvalidArgumentException("BSON regular expression contains a null character");
}


} // namespace Poco::BSON
