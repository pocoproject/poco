//
// ElementName.cpp
//
// Library: BSON
// Package: BSON
// Module:  ElementName
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/ElementName.h"
#include "Poco/Exception.h"


namespace Poco::BSON {


void Impl::throwNullCharacterInName()
{
	throw Poco::InvalidArgumentException("BSON name contains a null character");
}


void Impl::throwNullNamePointer()
{
	throw Poco::InvalidArgumentException("BSON name is a null pointer");
}


} // namespace Poco::BSON
