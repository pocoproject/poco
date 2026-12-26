//
// ObjectId.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  ObjectId
//
// Definition of the ObjectId class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_ObjectId_INCLUDED
#define MongoDB_ObjectId_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/BSON/ObjectId.h"


namespace Poco::MongoDB {


using ObjectId = Poco::BSON::ObjectId;
	/// Poco::BSON::ObjectId under its MongoDB name.


// BSON Embedded Document
// spec: ObjectId
template<>
struct ElementTraits<ObjectId::Ptr>
{
	static constexpr int TypeId = 0x07;

	static std::string toString(const ObjectId::Ptr& id,
		int indent = 0,
		const std::string& fmt = "%02x")
	{
		return R"(")" + id->toString(fmt) + '"';
	}

	static void append(BSON::Writer& writer, const std::string& name, const ObjectId::Ptr& value, int /*depth*/)
	{
		writer.appendObjectId(name, *value);
	}
};


} // namespace Poco::MongoDB


#endif // MongoDB_ObjectId_INCLUDED
