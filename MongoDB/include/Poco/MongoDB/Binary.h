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
#include "Poco/BSON/Format.h"
#include <span>
#include <utility>


namespace Poco::MongoDB {


using Binary = Poco::BSON::Binary;
	/// Poco::BSON::Binary under its MongoDB name.


// BSON Embedded Document
// spec: binary
template<>
struct ElementTraits<Binary::Ptr>
{
	static constexpr int TypeId = 0x05;

	static std::string toString(const Binary::Ptr& value, int indent = 0)
	{
		return value.isNull() ? R"("<null>")" : value->toString();
	}

	static void append(BSON::Writer& writer, const std::string& name, const Binary::Ptr& value, int depth);
		/// Throws InvalidArgumentException for a binary of the subtype SUBTYPE_BINARY_OLD whose
		/// inner length disagrees with its data.
};


inline void ElementTraits<Binary::Ptr>::append(BSON::Writer& writer, const std::string& name, const Binary::Ptr& value, int /*depth*/)
{
	std::span<const unsigned char> data(value->buffer().begin(), value->buffer().size());
	if (value->subtype() == Binary::SUBTYPE_BINARY_OLD)
	{
		// The buffer holds the inner length field, which the writer writes itself.
		if (data.size() < BSON::Impl::INT32_SIZE ||
			std::cmp_not_equal(BSON::Impl::loadInt32(reinterpret_cast<const char*>(data.data())), data.size() - BSON::Impl::INT32_SIZE))
			throw InvalidArgumentException("BSON binary " + name + " of the old binary subtype has an inner length that disagrees with its data");
		data = data.subspan(BSON::Impl::INT32_SIZE);
	}
	writer.appendBinary(name, data, value->subtype());
}


} // namespace Poco::MongoDB


#endif // MongoDB_Binary_INCLUDED
