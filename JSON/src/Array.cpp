//
// Array.cpp
//
// Library: JSON
// Package: JSON
// Module:  Array
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/JSONString.h"
#include <sstream>
#include <string>
#include <typeinfo>


using Poco::Dynamic::Var;

// Explicitly instantiated shared pointer in JSON library is required to
// have known instance of the pointer to be used with VarHolder when
// compiling with -fvisibility=hidden
#if defined(POCO_OS_FAMILY_WINDOWS) && defined(JSON_EXPORTS)
template class JSON_API Poco::SharedPtr<Poco::JSON::Array>;
#else
template class Poco::SharedPtr<Poco::JSON::Array>;
#endif


namespace Poco::JSON {


Array::Array(int options):
	_escapeUnicode((options & Poco::JSON_ESCAPE_UNICODE) != 0),
	_lowercaseHex((options & Poco::JSON_LOWERCASE_HEX) != 0)
{
}


Var Array::get(unsigned int index) const
{
	Var value;
	try
	{
		value = _values.at(index);
	}
	catch (std::out_of_range&)
	{
		//Ignore, we return an empty value
	}
	return value;
}


Array::Ptr Array::getArray(unsigned int index) const
{
	Array::Ptr result;

	Var value = get(index);
	if (value.type() == typeid(Array::Ptr))
	{
		result = value.extract<Array::Ptr>();
	}
	return result;
}


Object::Ptr Array::getObject(unsigned int index) const
{
	Object::Ptr result;

	Var value = get(index);
	if (value.type() == typeid(Object::Ptr))
	{
		result = value.extract<Object::Ptr>();
	}
	return result;
}


bool Array::isNull(unsigned int index) const
{
	if (index < _values.size())
	{
		Dynamic::Var value = _values[index];
		return value.isEmpty();
	}
	return true;
}


bool Array::isObject(unsigned int index) const
{
	Var value = get(index);
	return isObject(value);
}


bool Array::isObject(const Dynamic::Var& value) const
{
	return value.type() == typeid(Object::Ptr);
}


bool Array::isObject(ConstIterator& it) const
{
	return it!= end() && isObject(*it);
}


void Array::stringify(std::ostream& out, unsigned int indent, int step) const
{
	int options = 0;
	options |= _escapeUnicode ? Poco::JSON_ESCAPE_UNICODE : 0;
	options |= _lowercaseHex ? Poco::JSON_LOWERCASE_HEX : 0;

	stringify(out, indent, step, options);
}


void Array::stringify(std::ostream& out, unsigned int indent, int step, int options) const
{
	const int stringOptions = Poco::JSON_WRAP_STRINGS | (options & (Poco::JSON_ESCAPE_UNICODE | Poco::JSON_LOWERCASE_HEX));

	if (step == -1) step = static_cast<int>(indent);

	out << "[";

	if (indent > 0) out << std::endl;

	for (auto it = _values.begin(); it != _values.end();)
	{
		for (unsigned int i = 0; i < indent; i++) out << ' ';

		Stringifier::stringify(*it, out, indent + static_cast<unsigned int>(step), step, stringOptions);

		if (++it != _values.end())
		{
			out << ",";
			if (step > 0) out << '\n';
		}
	}

	if (step > 0) out << '\n';

	if (step > 0 && indent >= static_cast<unsigned int>(step)) indent -= static_cast<unsigned int>(step);

	for (unsigned int i = 0; i < indent; i++) out << ' ';

	out << "]";
}


Array::operator Poco::Dynamic::Array () const
{
	Poco::Dynamic::Array vec;

	for (const auto& value: _values)
	{
		if (isObject(value))
		{
			const auto& pObject = value.extract<Object::Ptr>();
			vec.push_back(pObject.isNull() ? Var() : Var(Object::makeStruct(pObject)));
		}
		else if (isArray(value))
		{
			const auto& pArray = value.extract<Array::Ptr>();
			vec.push_back(pArray.isNull() ? Var() : Var(makeArray(pArray)));
		}
		else if (value.type() == typeid(Object))
			vec.emplace_back(static_cast<Poco::DynamicStruct>(value.extract<Object>()));
		else if (value.type() == typeid(Array))
			vec.emplace_back(static_cast<Poco::Dynamic::Array>(value.extract<Array>()));
		else
			vec.push_back(value);
	}

	return vec;
}


Poco::Dynamic::Array Array::makeArray(const JSON::Array::Ptr& arr)
{
	return *arr;
}


void Array::clear()
{
	_values.clear();
}


} // namespace Poco::JSON


namespace Poco::Dynamic {


//
// VarHolderImpl<JSON::Array::Ptr>
//


const std::type_info& VarHolderImpl<JSON::Array::Ptr>::type() const
{
	return typeid(JSON::Array::Ptr);
}


void VarHolderImpl<JSON::Array::Ptr>::convert(bool& value) const
{
	value = !_val.isNull() && _val->size() > 0;
}


void VarHolderImpl<JSON::Array::Ptr>::convert(std::string& s) const
{
	std::ostringstream oss;
	_val->stringify(oss);
	s = oss.str();
}


void VarHolderImpl<JSON::Array::Ptr>::appendJSON(std::string& json) const
{
	if (_val.isNull()) json.append("null");
	else VarHolder::appendJSON(json);
}


//
// VarHolderImpl<JSON::Array>
//


const std::type_info& VarHolderImpl<JSON::Array>::type() const
{
	return typeid(JSON::Array);
}


void VarHolderImpl<JSON::Array>::convert(bool& value) const
{
	value = _val.size() > 0;
}


void VarHolderImpl<JSON::Array>::convert(std::string& s) const
{
	std::ostringstream oss;
	_val.stringify(oss);
	s = oss.str();
}


} // namespace Poco::Dynamic
