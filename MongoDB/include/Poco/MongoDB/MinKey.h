//
// MinKey.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  MinKey
//
// Definition of the MinKey sentinel type.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_MinKey_INCLUDED
#define MongoDB_MinKey_INCLUDED


#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/MongoDB.h"
#include "Poco/BSON/MinKey.h"


namespace Poco::MongoDB {


using MinKey = Poco::BSON::MinKey;
	/// Poco::BSON::MinKey under its MongoDB name.


template<>
struct ElementTraits<MinKey>
{
	enum { TypeId = 0xFF };

	static std::string toString(const MinKey& /*value*/, int /*indent*/ = 0)
	{
		return "{\"$minKey\": 1}";
	}

	static void append(BSON::Writer& writer, const std::string& name, const MinKey& /*value*/, int /*depth*/)
	{
		writer.appendMinKey(name);
	}
};


template<>
inline void BSONReader::read<MinKey>(MinKey& /*to*/)
{
}


template<>
inline void BSONWriter::write<MinKey>(const MinKey& /*from*/)
{
}


} // namespace Poco::MongoDB


#endif // MongoDB_MinKey_INCLUDED
