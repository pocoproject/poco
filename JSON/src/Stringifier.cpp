//
// Stringifier.cpp
//
// Library: JSON
// Package: JSON
// Module:  Stringifier
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/JSON/Stringifier.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/String.h"


using Poco::Dynamic::Var;


namespace Poco::JSON {


void Stringifier::stringify(const Var& any, std::ostream& out, unsigned int indent, int step, int options)
{
	if (step == -1) step = static_cast<int>(indent);

	const auto stringifyPtr = [&](const auto& ptr)
	{
		if (ptr.isNull()) out << "null";
		else ptr->stringify(out, indent, step, options);
	};

	if (any.type() == typeid(Object))
	{
		any.extract<Object>().stringify(out, indent, step, options);
	}
	else if (any.type() == typeid(Array))
	{
		any.extract<Array>().stringify(out, indent, step, options);
	}
	else if (any.type() == typeid(Object::Ptr))
	{
		stringifyPtr(any.extract<Object::Ptr>());
	}
	else if (any.type() == typeid(Array::Ptr))
	{
		stringifyPtr(any.extract<Array::Ptr>());
	}
	else if (any.isEmpty())
	{
		out << "null";
	}
	else if (any.isNumeric() || any.isBoolean())
	{
		auto value = any.convert<std::string>();
		if ((Poco::icompare(value, "nan") == 0) ||
			(Poco::icompare(value, "inf") == 0) ||
			(Poco::icompare(value, "-inf") == 0)) value = "null";
		if (any.type() == typeid(char)) formatString(Poco::Dynamic::Impl::toUTF8(any.extract<char>()), out, options);
		else out << value;
	}
	else if (any.isString() || any.isDateTime() || any.isDate() || any.isTime() || any.isUUID())
	{
		auto value = any.convert<std::string>();
		formatString(value, out, options);
	}
	else
	{
		std::string json;
		any.appendJSON(json);
		out << json;
	}
}


void Stringifier::formatString(const std::string& value, std::ostream& out, int options)
{
	Poco::toJSON(value, out, options);
}


} // namespace Poco::JSON
