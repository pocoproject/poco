//
// JSONCopy.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  JSONCopy
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "JSONCopy.h"
#include "Poco/JSON/Array.h"
#include <typeinfo>


namespace Poco::AI::MCP {


namespace
{
	Poco::JSON::Array::Ptr copyArray(const Poco::JSON::Array& array)
	{
		Poco::JSON::Array::Ptr pCopy = new Poco::JSON::Array;
		for (const auto& element: array)
		{
			pCopy->add(copyValue(element));
		}
		return pCopy;
	}
}


Poco::JSON::Object::Ptr copyObject(const Poco::JSON::Object& object)
{
	Poco::JSON::Object::Ptr pCopy = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	for (const std::string& name: object.getNames())
	{
		pCopy->set(name, copyValue(object.get(name)));
	}
	return pCopy;
}


Poco::Dynamic::Var copyValue(const Poco::Dynamic::Var& value)
{
	if (value.type() == typeid(Poco::JSON::Object::Ptr))
	{
		const Poco::JSON::Object::Ptr& pObject = value.extract<Poco::JSON::Object::Ptr>();
		return pObject.isNull() ? value : Poco::Dynamic::Var(copyObject(*pObject));
	}
	if (value.type() == typeid(Poco::JSON::Array::Ptr))
	{
		const Poco::JSON::Array::Ptr& pArray = value.extract<Poco::JSON::Array::Ptr>();
		return pArray.isNull() ? value : Poco::Dynamic::Var(copyArray(*pArray));
	}
	if (value.type() == typeid(Poco::JSON::Object))
	{
		return copyObject(value.extract<Poco::JSON::Object>());
	}
	if (value.type() == typeid(Poco::JSON::Array))
	{
		return copyArray(value.extract<Poco::JSON::Array>());
	}
	return value;
}


} // namespace Poco::AI::MCP
