//
// Decimal128.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Decimal128
//
// Definition of the Decimal128 BSON value type.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Decimal128_INCLUDED
#define MongoDB_Decimal128_INCLUDED


#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/MongoDB.h"
#include "Poco/BSON/Decimal128.h"
#include <string>


namespace Poco::MongoDB {


using Decimal128 = Poco::BSON::Decimal128;
	/// Poco::BSON::Decimal128 under its MongoDB name.


template<>
struct ElementTraits<Decimal128::Ptr>
{
	enum { TypeId = 0x13 };

	static std::string toString(const Decimal128::Ptr& value, int /*indent*/ = 0)
	{
		if (!value) return "null";
		std::string result;
		result.reserve(48);
		result += "{\"$numberDecimal\": \"";
		result += value->toString();
		result += "\"}";
		return result;
	}

	static void append(BSON::Writer& writer, const std::string& name, const Decimal128::Ptr& value, int /*depth*/)
	{
		writer.appendDecimal128(name, *value);
	}
};


template<>
inline void BSONReader::read<Decimal128::Ptr>(Decimal128::Ptr& to)
{
	Poco::UInt64 low;
	Poco::UInt64 high;
	_reader >> low >> high;
	to = new Decimal128(low, high);
}


template<>
inline void BSONWriter::write<Decimal128::Ptr>(const Decimal128::Ptr& from)
{
	_writer << from->low() << from->high();
}


} // namespace Poco::MongoDB


#endif // MongoDB_Decimal128_INCLUDED
