//
// VarHolder.cpp
//
// Library: BSON
// Package: BSON
// Module:  VarHolder
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/VarHolder.h"
#include "Poco/BSON/Format.h"
#include "Poco/Format.h"
#include "Poco/JSONString.h"
#include "Poco/Types.h"
#include <limits>
#include <string>
#include <typeinfo>


namespace Poco::Dynamic {


const std::type_info& VarHolderImpl<Poco::BSON::Binary>::type() const
{
	return typeid(Poco::BSON::Binary);
}


void VarHolderImpl<Poco::BSON::Binary>::convert(std::string& val) const
{
	val = Poco::format(R"({ "$binary": { "base64": "%s", "subType": "%02x" } })",
		Poco::BSON::Impl::base64Of(_val.buffer()), static_cast<unsigned>(_val.subtype()));
}


const std::type_info& VarHolderImpl<Poco::BSON::BSONTimestamp>::type() const
{
	return typeid(Poco::BSON::BSONTimestamp);
}


void VarHolderImpl<Poco::BSON::BSONTimestamp>::convert(std::string& val) const
{
	// The seconds and the increment as the Writer stores them, in the high and the low 32 bits.
	const Poco::UInt64 encoded = Poco::BSON::encodeTimestamp(_val);
	val = Poco::format(R"({ "$timestamp": { "t": %u, "i": %u } })",
		static_cast<Poco::UInt32>(encoded >> std::numeric_limits<Poco::UInt32>::digits),
		static_cast<Poco::UInt32>(encoded & std::numeric_limits<Poco::UInt32>::max()));
}


const std::type_info& VarHolderImpl<Poco::BSON::MinKey>::type() const
{
	return typeid(Poco::BSON::MinKey);
}


void VarHolderImpl<Poco::BSON::MinKey>::convert(std::string& val) const
{
	val = R"({ "$minKey": 1 })";
}


const std::type_info& VarHolderImpl<Poco::BSON::MaxKey>::type() const
{
	return typeid(Poco::BSON::MaxKey);
}


void VarHolderImpl<Poco::BSON::MaxKey>::convert(std::string& val) const
{
	val = R"({ "$maxKey": 1 })";
}


const std::type_info& VarHolderImpl<Poco::BSON::Decimal128>::type() const
{
	return typeid(Poco::BSON::Decimal128);
}


void VarHolderImpl<Poco::BSON::Decimal128>::convert(std::string& val) const
{
	val = Poco::format(R"({ "$numberDecimal": "%s" })", _val.toString());
}


const std::type_info& VarHolderImpl<Poco::BSON::JavaScriptCode>::type() const
{
	return typeid(Poco::BSON::JavaScriptCode);
}


void VarHolderImpl<Poco::BSON::JavaScriptCode>::convert(std::string& val) const
{
	val = Poco::format(R"({ "$code": %s })", Poco::toJSON(_val.getCode()));
}


const std::type_info& VarHolderImpl<Poco::BSON::ObjectId>::type() const
{
	return typeid(Poco::BSON::ObjectId);
}


void VarHolderImpl<Poco::BSON::ObjectId>::convert(std::string& val) const
{
	val = Poco::format(R"({ "$oid": "%s" })", _val.toString());
}


const std::type_info& VarHolderImpl<Poco::BSON::RegularExpression>::type() const
{
	return typeid(Poco::BSON::RegularExpression);
}


void VarHolderImpl<Poco::BSON::RegularExpression>::convert(std::string& val) const
{
	std::string options = _val.getOptions();
	Poco::BSON::Impl::sortRegexOptions(options);
	val = Poco::format(R"({ "$regularExpression": { "pattern": %s, "options": %s } })",
		Poco::toJSON(_val.getPattern()), Poco::toJSON(options));
}


} // namespace Poco::Dynamic
