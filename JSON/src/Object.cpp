//
// Object.cpp
//
// Library: JSON
// Package: JSON
// Module:  Object
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/JSON/Object.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/LocalDateTime.h"
#include "Poco/Timestamp.h"
#include <iostream>
#include <sstream>
#include <string>
#include <typeinfo>


using Poco::Dynamic::Var;

// Explicitly instantiated shared pointer in JSON library is required to
// have known instance of the pointer to be used with VarHolder when
// compiling with -fvisibility=hidden

#if defined(POCO_OS_FAMILY_WINDOWS) && defined(JSON_EXPORTS)
template class JSON_API Poco::SharedPtr<Poco::JSON::Object>;
#else
template class Poco::SharedPtr<Poco::JSON::Object>;
#endif

namespace Poco::JSON {


Object::Object(int options):
	_preserveInsOrder((options & Poco::JSON_PRESERVE_KEY_ORDER) != 0),
	_escapeUnicode((options & Poco::JSON_ESCAPE_UNICODE) != 0),
	_lowercaseHex((options & Poco::JSON_LOWERCASE_HEX) != 0),
	_structModified(false),
	_ordStructModified(false)
{
}


// A copy builds its own cached conversions: shared ones would show the writes through one copy in the others.
Object::Object(const Object& other) :
	_values(other._values),
	_preserveInsOrder(other._preserveInsOrder),
	_escapeUnicode(other._escapeUnicode),
	_lowercaseHex(other._lowercaseHex),
	_structModified(true),
	_ordStructModified(true)
{
	syncKeys(other._keys);
}


Object::Object(Object&& other) noexcept(NOTHROW_MOVE_CONSTRUCTIBLE):
	_keys(std::move(other._keys)),
	_preserveInsOrder(other._preserveInsOrder),
	_escapeUnicode(other._escapeUnicode),
	_lowercaseHex(other._lowercaseHex),
	_pStruct(std::move(other._pStruct)),
	_pOrdStruct(std::move(other._pOrdStruct)),
	_structModified(other._structModified.load(std::memory_order_relaxed)),
	_ordStructModified(other._ordStructModified.load(std::memory_order_relaxed))
{
	// _values moves last: _keys refers to its nodes, and the move of _keys can throw.
	_values.swap(other._values);
}


Object::~Object() = default;


Object &Object::operator = (const Object &other)
{
	if (&other != this)
	{
		try
		{
			// _keys refers to the nodes of _values, which the assignment
			// of _values destroys or reuses
			_keys.clear();
			_values = other._values;
			_preserveInsOrder = other._preserveInsOrder;
			_escapeUnicode = other._escapeUnicode;
			_lowercaseHex = other._lowercaseHex;
			_pStruct = nullptr;
			_pOrdStruct = nullptr;
			_structModified.store(true, std::memory_order_relaxed);
			_ordStructModified.store(true, std::memory_order_relaxed);
			syncKeys(other._keys);
		}
		catch (...)
		{
			clear();
			throw;
		}
	}
	return *this;
}


Object& Object::operator = (Object&& other) noexcept
{
	_values = std::move(other._values);
	_keys = std::move(other._keys);
	_preserveInsOrder = other._preserveInsOrder;
	_escapeUnicode = other._escapeUnicode;
	_lowercaseHex = other._lowercaseHex;
	_pStruct = std::move(other._pStruct);
	_pOrdStruct = std::move(other._pOrdStruct);
	_structModified.store(other._structModified.load(std::memory_order_relaxed), std::memory_order_relaxed);
	_ordStructModified.store(other._ordStructModified.load(std::memory_order_relaxed), std::memory_order_relaxed);

	return *this;
}


void Object::syncKeys(const KeyList& keys)
{
	if(_preserveInsOrder)
	{
		// update iterators in _keys to point to copied _values
		for (const auto& key : keys) {
			auto itv = _values.find(key->first);
			poco_assert(itv != _values.end());
			_keys.emplace_back(itv);
		}
	}
}


Var Object::get(const std::string& key) const
{
	auto it = _values.find(key);
	if (it != _values.end())
	{
		return it->second;
	}

	return {};
}


Array::Ptr Object::getArray(const std::string& key) const
{
	auto it = _values.find(key);
	if ((it != _values.end()) && (it->second.type() == typeid(Array::Ptr)))
	{
		return it->second.extract<Array::Ptr>();
	}

	return nullptr;
}


Object::Ptr Object::getObject(const std::string& key) const
{
	auto it = _values.find(key);
	if ((it != _values.end()) && (it->second.type() == typeid(Object::Ptr)))
	{
		return it->second.extract<Object::Ptr>();
	}

	return nullptr;
}


void Object::getNames(NameList& names) const
{
	names.clear();
	if (_preserveInsOrder)
	{
		for (const auto& _key : _keys) {
			names.push_back(_key->first);
		}
	}
	else
	{
		for (const auto& _value : _values) {
			names.push_back(_value.first);
		}
	}
}


Object::NameList Object::getNames() const
{
	NameList names;
	getNames(names);
	return names;
}


void Object::stringify(std::ostream& out, unsigned int indent, int step) const
{
	int options = 0;
	options |= _escapeUnicode ? Poco::JSON_ESCAPE_UNICODE : 0;
	options |= _lowercaseHex ? Poco::JSON_LOWERCASE_HEX : 0;

	stringify(out, indent, step, options);
}


void Object::stringify(std::ostream& out, unsigned int indent, int step, int options) const
{
	const int stringOptions = Poco::JSON_WRAP_STRINGS | (options & (Poco::JSON_ESCAPE_UNICODE | Poco::JSON_LOWERCASE_HEX));

	if (step < 0) step = static_cast<int>(indent);

	if (!_preserveInsOrder)
		doStringify(_values, out, indent, step, stringOptions);
	else
		doStringify(_keys, out, indent, step, stringOptions);
}


Object& Object::set(const std::string& key, const Dynamic::Var& value)
{
	const auto [it, inserted] = _values.insert_or_assign(key, value);
	if (inserted && _preserveInsOrder) _keys.emplace_back(it);
	_structModified.store(true, std::memory_order_relaxed);
	_ordStructModified.store(true, std::memory_order_relaxed);
	return *this;
}


Poco::DynamicStruct Object::makeStruct(const Object::Ptr& obj)
{
	return makeStructImpl<Poco::DynamicStruct>(obj);
}


Poco::OrderedDynamicStruct Object::makeOrderedStruct(const Object::Ptr& obj)
{
	return makeStructImpl<Poco::OrderedDynamicStruct>(obj);
}

Object::operator const Poco::DynamicStruct& () const
{
	// Concurrent const conversions of an empty object must not write the cache.
	static const Poco::DynamicStruct EMPTY_STRUCT;
	if (_values.empty()) return EMPTY_STRUCT;

	if (_structModified.load(std::memory_order_relaxed))
	{
		auto it = _values.begin();
		const auto end = _values.end();
		resetDynStruct(_pStruct);
		for (; it != end; ++it)
		{
			if (isObject(it))
			{
				_pStruct->insert(it->first, makeStruct(getObject(it->first)));
			}
			else if (isArray(it))
			{
				_pStruct->insert(it->first, Poco::JSON::Array::makeArray(getArray(it->first)));
			}
			else
			{
				_pStruct->insert(it->first, it->second);
			}
		}
		_structModified.store(false, std::memory_order_relaxed);
	}

	return *_pStruct;
}


Object::operator const Poco::OrderedDynamicStruct& () const
{
	static const Poco::OrderedDynamicStruct EMPTY_STRUCT;
	if (_values.empty()) return EMPTY_STRUCT;

	if (_ordStructModified.load(std::memory_order_relaxed))
	{
		if (_preserveInsOrder)
		{
			auto it = _keys.begin();
			const auto end = _keys.end();
			resetDynStruct(_pOrdStruct);
			for (; it != end; ++it)
			{
				if (isObject((*it)->first))
				{
					_pOrdStruct->insert((*it)->first, makeOrderedStruct(getObject((*it)->first)));
				}
				else if (isArray((*it)->first))
				{
					_pOrdStruct->insert((*it)->first, Poco::JSON::Array::makeArray(getArray((*it)->first)));
				}
				else
				{
					_pOrdStruct->insert((*it)->first, (*it)->second);
				}
			}
		}
		else
		{
			auto it = _values.begin();
			const auto end = _values.end();
			resetDynStruct(_pOrdStruct);
			for (; it != end; ++it)
			{
				if (isObject(it))
				{
					_pOrdStruct->insert(it->first, makeOrderedStruct(getObject(it->first)));
				}
				else if (isArray(it))
				{
					_pOrdStruct->insert(it->first, Poco::JSON::Array::makeArray(getArray(it->first)));
				}
				else
				{
					_pOrdStruct->insert(it->first, it->second);
				}
			}
		}
		_ordStructModified.store(false, std::memory_order_relaxed);
	}

	return *_pOrdStruct;
}


void Object::clear()
{
	_values.clear();
	_keys.clear();
	_pStruct = nullptr;
	_pOrdStruct = nullptr;
	_structModified.store(true, std::memory_order_relaxed);
	_ordStructModified.store(true, std::memory_order_relaxed);
}


} // namespace Poco::JSON


namespace Poco::Dynamic {


//
// VarHolderImpl<JSON::Object::Ptr>
//


const std::type_info& VarHolderImpl<JSON::Object::Ptr>::type() const
{
	return typeid(JSON::Object::Ptr);
}


void VarHolderImpl<JSON::Object::Ptr>::convert(bool& value) const
{
	value = !_val.isNull() && _val->size() > 0;
}


void VarHolderImpl<JSON::Object::Ptr>::convert(std::string& s) const
{
	std::ostringstream oss;
	_val->stringify(oss);
	s = oss.str();
}


void VarHolderImpl<JSON::Object::Ptr>::convert(DateTime& /*val*/) const
{
	throw NotImplementedException("Conversion not implemented: JSON:Object => DateTime");
}


void VarHolderImpl<JSON::Object::Ptr>::convert(LocalDateTime& /*ldt*/) const
{
	throw NotImplementedException("Conversion not implemented: JSON:Object => LocalDateTime");
}


void VarHolderImpl<JSON::Object::Ptr>::convert(Timestamp& /*ts*/) const
{
	throw NotImplementedException("Conversion not implemented: JSON:Object => Timestamp");
}


//
// VarHolderImpl<JSON::Object>
//


const std::type_info& VarHolderImpl<JSON::Object>::type() const
{
	return typeid(JSON::Object);
}


void VarHolderImpl<JSON::Object>::convert(bool& value) const
{
	value = _val.size() > 0;
}


void VarHolderImpl<JSON::Object>::convert(std::string& s) const
{
	std::ostringstream oss;
	_val.stringify(oss);
	s = oss.str();
}


void VarHolderImpl<JSON::Object>::convert(DateTime& /*val*/) const
{
	throw NotImplementedException("Conversion not implemented: JSON:Object => DateTime");
}


void VarHolderImpl<JSON::Object>::convert(LocalDateTime& /*ldt*/) const
{
	throw NotImplementedException("Conversion not implemented: JSON:Object => LocalDateTime");
}


void VarHolderImpl<JSON::Object>::convert(Timestamp& /*ts*/) const
{
	throw NotImplementedException("Conversion not implemented: JSON:Object => Timestamp");
}


} // namespace Poco::Dynamic
