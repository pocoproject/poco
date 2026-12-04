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


namespace Poco::BSON {


void Impl::throwTimestampOutOfRange()
{
	throw Poco::RangeException("BSON timestamp must be between 1970-01-01T00:00:00Z and 2106-02-07T06:28:15Z");
}


} // namespace Poco::BSON
