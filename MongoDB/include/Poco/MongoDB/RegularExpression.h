//
// RegularExpression.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  RegularExpression
//
// Definition of the RegularExpression class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_RegularExpression_INCLUDED
#define MongoDB_RegularExpression_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/BSON/RegularExpression.h"


namespace Poco::MongoDB {


using RegularExpression = Poco::BSON::RegularExpression;
	/// Poco::BSON::RegularExpression under its MongoDB name.


// BSON Regex
// spec: cstring cstring
template<>
struct ElementTraits<RegularExpression::Ptr>
{
	enum { TypeId = 0x0B };

	static std::string toString(const RegularExpression::Ptr& value, int indent = 0)
	{
		if (value.isNull())
		{
			return "null";
		}

		// Format as /pattern/options similar to MongoDB shell, quoted for valid JSON
		std::string formatted;
		formatted.reserve(value->getPattern().size() + value->getOptions().size() + 2);
		formatted += '/';
		formatted += value->getPattern();
		formatted += '/';
		formatted += value->getOptions();
		return ElementTraits<std::string>::toString(formatted, indent);
	}

	static void append(BSON::Writer& writer, const std::string& name, const RegularExpression::Ptr& value, int /*depth*/)
	{
		writer.appendRegularExpression(name, value->getPattern(), value->getOptions());
	}
};


template<>
inline void BSONReader::read<RegularExpression::Ptr>(RegularExpression::Ptr& to)
{
	std::string pattern = readCString();
	std::string options = readCString();

	to = new RegularExpression(pattern, options);
}


template<>
inline void BSONWriter::write<RegularExpression::Ptr>(const RegularExpression::Ptr& from)
{
	writeCString(from->getPattern());
	writeCString(from->getOptions());
}


} // namespace Poco::MongoDB


#endif // MongoDB_RegularExpression_INCLUDED
