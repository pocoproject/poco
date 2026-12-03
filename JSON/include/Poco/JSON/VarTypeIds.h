//
// VarTypeIds.h
//
// Library: JSON
// Package: JSON
// Module:  VarTypeIds
//
// Definition of the type ids of the value types of the JSON library,
// which Var recognizes by a type id.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSON_VarTypeIds_INCLUDED
#define JSON_VarTypeIds_INCLUDED


#include "Poco/JSON/JSON.h"
#include "Poco/ValueTypeId.h"
#include "Poco/SharedPtr.h"
#include "Poco/Dynamic/VarTypeIds.h"


namespace Poco::JSON {


class JSON_API Array;
class JSON_API Object;


namespace Impl {


enum class VarTypeId: unsigned char
	/// The type ids of the value types of the JSON library that Var recognizes by a type id.
	/// They follow the rule of Poco::Impl::ValueTypeId.
{
	ARRAY_PTR = 128,
	ARRAY = 129,
	OBJECT_PTR = 130,
	OBJECT = 131
};


static_assert(static_cast<unsigned char>(VarTypeId::ARRAY_PTR) >= Poco::Impl::JSON_FIRST_TYPE_ID &&
	static_cast<unsigned char>(VarTypeId::OBJECT) <= Poco::Impl::JSON_LAST_TYPE_ID,
	"the Var holder types of the JSON library must fit into its type id range");


} // namespace Impl


} // namespace Poco::JSON


namespace Poco::Dynamic::Impl {


POCO_VAR_TYPE_ID(Poco::JSON::Impl::VarTypeId::ARRAY_PTR, SharedPtr<Poco::JSON::Array>);
POCO_VAR_TYPE_ID(Poco::JSON::Impl::VarTypeId::ARRAY, Poco::JSON::Array);
POCO_VAR_TYPE_ID(Poco::JSON::Impl::VarTypeId::OBJECT_PTR, SharedPtr<Poco::JSON::Object>);
POCO_VAR_TYPE_ID(Poco::JSON::Impl::VarTypeId::OBJECT, Poco::JSON::Object);


} // namespace Poco::Dynamic::Impl


#endif // JSON_VarTypeIds_INCLUDED
