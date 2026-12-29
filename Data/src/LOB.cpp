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
#include "Poco/Base64Encoder.h"
#include "Poco/Exception.h"
#include <sstream>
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


void VarHolderImpl<Poco::Data::BLOB>::appendJSON(std::string& json) const
{
	std::ostringstream text;
	Base64Encoder encoder(text);
	encoder.rdbuf()->setLineLength(0);
	encoder.write(reinterpret_cast<const char*>(_val.rawContent()), static_cast<std::streamsize>(_val.size()));
	if (!encoder || encoder.close() != 0) throw Poco::IOException("Failed to encode BLOB");
	json.push_back('"');
	json.append(text.str());
	json.push_back('"');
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


void VarHolderImpl<Poco::Data::CLOB>::appendJSON(std::string& json) const
{
	appendStringAsJSON(json);
}


} // namespace Poco::Dynamic
