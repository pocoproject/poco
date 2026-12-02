//
// LOB.cpp
//
// Library: Data
// Package: DataCore
// Module:  LOB
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/LOB.h"
#include <string>
#include <typeinfo>


namespace Poco::Dynamic {


//
// VarHolderImpl<Poco::Data::BLOB>
//


const std::type_info& VarHolderImpl<Poco::Data::BLOB>::type() const
{
	return typeid(Poco::Data::BLOB);
}


void VarHolderImpl<Poco::Data::BLOB>::convert(std::string& val) const
{
	val.assign(_val.begin(), _val.end());
}


//
// VarHolderImpl<Poco::Data::CLOB>
//


const std::type_info& VarHolderImpl<Poco::Data::CLOB>::type() const
{
	return typeid(Poco::Data::CLOB);
}


void VarHolderImpl<Poco::Data::CLOB>::convert(std::string& val) const
{
	val.assign(_val.begin(), _val.end());
}


} // namespace Poco::Dynamic
