//
// VarTypeIds.h
//
// Library: Data
// Package: DataCore
// Module:  VarTypeIds
//
// Definition of the type ids of the value types of the Data library,
// which Var recognizes by a type id.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_VarTypeIds_INCLUDED
#define Data_VarTypeIds_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/ValueTypeId.h"
#include "Poco/Dynamic/VarTypeIds.h"


namespace Poco::Data {


class Date;
class Time;

template <typename T>
class LOB;


namespace Impl {


enum class VarTypeId: unsigned char
	/// The type ids of the value types of the Data library that Var recognizes by a type id.
	/// They follow the rule of Poco::Impl::ValueTypeId.
{
	DATE = 160,
	TIME = 161,
	BLOB = 162,
	CLOB = 163
};


static_assert(static_cast<unsigned char>(VarTypeId::DATE) >= Poco::Impl::DATA_FIRST_TYPE_ID &&
	static_cast<unsigned char>(VarTypeId::CLOB) <= Poco::Impl::DATA_LAST_TYPE_ID,
	"the Var holder types of the Data library must fit into its type id range");


} // namespace Impl


} // namespace Poco::Data


namespace Poco::Dynamic::Impl {


POCO_VAR_TYPE_ID(Poco::Data::Impl::VarTypeId::DATE, Poco::Data::Date);
POCO_VAR_TYPE_ID(Poco::Data::Impl::VarTypeId::TIME, Poco::Data::Time);
POCO_VAR_TYPE_ID(Poco::Data::Impl::VarTypeId::BLOB, Poco::Data::LOB<unsigned char>);
POCO_VAR_TYPE_ID(Poco::Data::Impl::VarTypeId::CLOB, Poco::Data::LOB<char>);


} // namespace Poco::Dynamic::Impl


#endif // Data_VarTypeIds_INCLUDED
