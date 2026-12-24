//
// JavaScriptCode.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  JavaScriptCode
//
// Definition of the JavaScriptCode class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_JavaScriptCode_INCLUDED
#define MongoDB_JavaScriptCode_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/BSON/JavaScriptCode.h"


namespace Poco::MongoDB {


using JavaScriptCode = Poco::BSON::JavaScriptCode;
	/// Poco::BSON::JavaScriptCode under its MongoDB name.


// BSON JavaScript code
// spec: string
template<>
struct ElementTraits<JavaScriptCode::Ptr>
{
	static constexpr int TypeId = 0x0D;

	static std::string toString(const JavaScriptCode::Ptr& value, int indent = 0)
	{
		if (value.isNull()) return R"("<null>")";
		return ElementTraits<std::string>::toString(value->getCode(), indent);
	}

	static void append(BSON::Writer& writer, const std::string& name, const JavaScriptCode::Ptr& value, int /*depth*/)
	{
		writer.appendJavaScriptCode(name, value->getCode());
	}
};


} // namespace Poco::MongoDB


#endif // MongoDB_JavaScriptCode_INCLUDED
