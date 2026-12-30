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
#include "Poco/Ascii.h"
#include "Poco/UTF8String.h"
#include <algorithm>
#include <iterator>


using Poco::Dynamic::Var;


namespace Poco::JSON {


namespace
{
	void writeJSON(const std::string& json, std::ostream& out, int options)
		/// Writes JSON text with its strings as formatString() writes them
		/// with these options.
	{
		const bool escapeUnicode = (options & Poco::JSON_ESCAPE_UNICODE) != 0;
		const bool lowercaseHex = (options & Poco::JSON_LOWERCASE_HEX) != 0;
		if (!escapeUnicode && !lowercaseHex)
		{
			out << json;
			return;
		}

		// The characters that only UTF8::escape() escapes. They occur only in strings.
		const auto isEscaped = [escapeUnicode](char c)
		{
			return escapeUnicode && (c == '/' || static_cast<unsigned char>(c) >= 0x7F);
		};

		std::string text;
		text.reserve(json.size());
		const auto end = json.end();
		for (auto it = json.begin(); it != end;)
		{
			if (*it == '\\' && end - it >= 2)
			{
				const auto length = (it[1] == 'u' && end - it >= 6) ? 6 : 2;
				text.append(it, it + 2);
				std::transform(it + 2, it + length, std::back_inserter(text),
					[lowercaseHex](char c) { return static_cast<char>(lowercaseHex ? Poco::Ascii::toLower(c) : Poco::Ascii::toUpper(c)); });
				it += length;
			}
			else if (isEscaped(*it))
			{
				const auto first = it;
				it = std::find_if_not(it, end, isEscaped);
				text += Poco::UTF8::escape(first, it, true, lowercaseHex);
			}
			else text += *it++;
		}
		out << text;
	}
}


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
		writeJSON(json, out, options);
	}
}


void Stringifier::formatString(const std::string& value, std::ostream& out, int options)
{
	Poco::toJSON(value, out, options);
}


} // namespace Poco::JSON
