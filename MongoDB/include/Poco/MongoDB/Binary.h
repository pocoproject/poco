//
// Binary.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Binary
//
// Definition of the Binary class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Binary_INCLUDED
#define MongoDB_Binary_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/BSON/Binary.h"


namespace Poco::MongoDB {


using Binary = Poco::BSON::Binary;
	/// Poco::BSON::Binary under its MongoDB name.


// BSON Embedded Document
// spec: binary
template<>
struct ElementTraits<Binary::Ptr>
{
	enum { TypeId = 0x05 };

	static std::string toString(const Binary::Ptr& value, int indent = 0)
	{
		return value.isNull() ? R"("<null>")" : value->toString();
	}
};


inline Binary::Ptr BSONReader::readBinary(Int32& available)
{
	need(5, available, "binary header");
	Int32 size = 0;
	unsigned char subtype = 0;
	_reader >> size >> subtype;
	checkStream();
	available -= 5;
	if (size < 0)
		throw DataFormatException("Invalid BSON binary size: " + std::to_string(size));
	need(size, available, "binary");
	Binary::Ptr binary = new Binary(size, subtype);
	if (size > 0)
	{
		_reader.readRaw(reinterpret_cast<char*>(binary->buffer().begin()), size);
		checkStream();
	}
	available -= size;
	return binary;
}


template<>
inline void BSONReader::read<Binary::Ptr>(Binary::Ptr& to)
{
	Int32 available = MAX_MESSAGE_SIZE_BYTES;
	to = readBinary(available);
}


template<>
inline void BSONWriter::write<Binary::Ptr>(const Binary::Ptr& from)
{
	_writer << static_cast<Poco::Int32>(from->buffer().size());
	_writer << from->subtype();
	_writer.writeRaw(reinterpret_cast<const char*>(from->buffer().begin()), from->buffer().size());
}


} // namespace Poco::MongoDB


#endif // MongoDB_Binary_INCLUDED
