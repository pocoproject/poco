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
#include <utility>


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
	_modified(false),
	_escapeUnicode((options & Poco::JSON_ESCAPE_UNICODE) != 0),
	_lowercaseHex((options & Poco::JSON_LOWERCASE_HEX) != 0)
{
}


Array::Array(const Array& other):
	_values(other._values),
	_modified(true),
	_escapeUnicode(other._escapeUnicode),
	_lowercaseHex(other._lowercaseHex)
{
}


Array::Array(Array&& other) noexcept:
	_values(std::move(other._values)),
	_pArray(std::move(other._pArray)),
	_modified(other._modified.load(std::memory_order_relaxed)),
	_escapeUnicode(other._escapeUnicode),
	_lowercaseHex(other._lowercaseHex)
{
}


Array& Array::operator = (const Array& other)
{
	if (&other != this)
	{
		// the cached array is generated again on request, also if the
		// assignment of _values throws
		_pArray = nullptr;
		_modified.store(true, std::memory_order_relaxed);
		_values = other._values;
		_escapeUnicode = other._escapeUnicode;
		_lowercaseHex = other._lowercaseHex;
	}
	return *this;
}


Array& Array::operator = (Array&& other) noexcept
{
	_values = std::move(other._values);
	_pArray = std::move(other._pArray);
	_modified.store(other._modified.load(std::memory_order_relaxed), std::memory_order_relaxed);
	_escapeUnicode = other._escapeUnicode;
	_lowercaseHex = other._lowercaseHex;

	return *this;
}


Array::~Array() = default;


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


void Array::resetDynArray() const
{
	if (_pArray == nullptr)
		_pArray = new Poco::Dynamic::Array;
	else
		_pArray->clear();
}


Array::operator const Poco::Dynamic::Array& () const
{
	// Concurrent const conversions of an empty array must not write the cache.
	static const Poco::Dynamic::Array EMPTY_ARRAY;
	if (_values.empty()) return EMPTY_ARRAY;

	if (_modified.load(std::memory_order_relaxed))
	{
		auto it = _values.begin();
		const auto end = _values.end();
		resetDynArray();
		int index = 0;
		for (; it != end; ++it, ++index)
		{
			if (isObject(it))
			{
				_pArray->insert(_pArray->end(), Poco::JSON::Object::makeStruct(getObject(index)));
			}
			else if (isArray(it))
			{
				_pArray->insert(_pArray->end(), makeArray(getArray(index)));
			}
			else
			{
				_pArray->insert(_pArray->end(), *it);
			}
		}
		_modified.store(false, std::memory_order_relaxed);
	}

	return *_pArray;
}


Poco::Dynamic::Array Array::makeArray(const JSON::Array::Ptr& arr)
{
	Poco::Dynamic::Array vec;

	auto it  = arr->begin();
	const auto end = arr->end();
	int index = 0;
	for (; it != end; ++it, ++index)
	{
		if (arr->isObject(it))
		{
			Object::Ptr pObj = arr->getObject(index);
			DynamicStruct str = Poco::JSON::Object::makeStruct(pObj);
			vec.insert(vec.end(), std::move(str));
		}
		else if (arr->isArray(it))
		{
			Array::Ptr pArr = arr->getArray(index);
			std::vector<Poco::Dynamic::Var> v = makeArray(pArr);
			vec.insert(vec.end(), std::move(v));
		}
		else
			vec.insert(vec.end(), *it);
	}

	return vec;
}


void Array::clear()
{
	_values.clear();
	_pArray = nullptr;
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
