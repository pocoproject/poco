//
// MaxKey.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  MaxKey
//
// Definition of the MaxKey sentinel type.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_MaxKey_INCLUDED
#define MongoDB_MaxKey_INCLUDED


#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/MongoDB.h"
#include "Poco/BSON/MaxKey.h"


namespace Poco::MongoDB {


using MaxKey = Poco::BSON::MaxKey;
	/// Poco::BSON::MaxKey under its MongoDB name.


template<>
struct ElementTraits<MaxKey>
{
	enum { TypeId = 0x7F };

	static std::string toString(const MaxKey& /*value*/, int /*indent*/ = 0)
	{
		return "{\"$maxKey\": 1}";
	}

	static void append(BSON::Writer& writer, const std::string& name, const MaxKey& /*value*/, int /*depth*/)
	{
		writer.appendMaxKey(name);
	}
};


template<>
inline void BSONReader::read<MaxKey>(MaxKey& /*to*/)
{
}


template<>
inline void BSONWriter::write<MaxKey>(const MaxKey& /*from*/)
{
}


} // namespace Poco::MongoDB


#endif // MongoDB_MaxKey_INCLUDED
