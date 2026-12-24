//
// VarTypeIds.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarTypeIds
//
// Definition of the type ids of the value types that Var
// recognizes by a type id.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_VarTypeIds_INCLUDED
#define Foundation_VarTypeIds_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/ValueTypeId.h"
#include "Poco/SharedPtr.h"
#include "Poco/UTFString.h"
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>


namespace Poco {


class DateTime;
class LocalDateTime;
class Timestamp;
class UUID;


} // namespace Poco


namespace Poco::JSON {


class Array;
class Object;


} // namespace Poco::JSON


namespace Poco::Data {


class Date;
class Time;

template <typename T>
class LOB;


} // namespace Poco::Data


namespace Poco::BSON {


class Binary;
struct BSONTimestamp;
class Decimal128;
class JavaScriptCode;
struct MaxKey;
struct MinKey;
class ObjectId;
class RegularExpression;


} // namespace Poco::BSON


namespace Poco::Dynamic {


class Var;
class VarHolder;

template <typename K, typename M, typename S>
class Struct;

template <typename K>
class Pair;


namespace Impl {


class VarTypeIds
	/// The type ids of the value types whose holders Var recognizes by a type id
	/// (see VarHolder::holderTypeId()). Only POCO assigns them.
{
public:
	VarTypeIds() = delete;

private:
	using List = Poco::Impl::TypeIdList<
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BOOLEAN, bool>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::CHAR, char>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::SIGNED_CHAR, signed char>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UNSIGNED_CHAR, unsigned char>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::SHORT, short>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UNSIGNED_SHORT, unsigned short>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::INT, int>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UNSIGNED_INT, unsigned>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::LONG, long>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UNSIGNED_LONG, unsigned long>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::LONG_LONG, long long>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UNSIGNED_LONG_LONG, unsigned long long>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::FLOAT, float>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DOUBLE, double>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::LONG_DOUBLE, long double>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::STRING, std::string>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UTF16_STRING, UTF16String>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DATE_TIME, DateTime>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::LOCAL_DATE_TIME, LocalDateTime>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::TIMESTAMP, Timestamp>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::UUID, UUID>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::VECTOR, std::vector<Var>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::LIST, std::list<Var>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DEQUE, std::deque<Var>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DYNAMIC_STRUCT,
			Struct<std::string, std::map<std::string, Var, std::less<>>, std::set<std::string, std::less<>>>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::INT_STRUCT,
			Struct<int, std::map<int, Var, std::less<>>, std::set<int, std::less<>>>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::STRING_PAIR, Pair<std::string>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::INT_PAIR, Pair<int>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::JSON_ARRAY_PTR, SharedPtr<Poco::JSON::Array>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::JSON_ARRAY, Poco::JSON::Array>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::JSON_OBJECT_PTR, SharedPtr<Poco::JSON::Object>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::JSON_OBJECT, Poco::JSON::Object>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DATA_DATE, Poco::Data::Date>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DATA_TIME, Poco::Data::Time>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DATA_BLOB, Poco::Data::LOB<unsigned char>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::DATA_CLOB, Poco::Data::LOB<char>>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_OBJECT_ID, Poco::BSON::ObjectId>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_BINARY, Poco::BSON::Binary>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_DECIMAL128, Poco::BSON::Decimal128>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_TIMESTAMP, Poco::BSON::BSONTimestamp>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_REGULAR_EXPRESSION, Poco::BSON::RegularExpression>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_JAVASCRIPT_CODE, Poco::BSON::JavaScriptCode>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_MIN_KEY, Poco::BSON::MinKey>,
		Poco::Impl::TypeIdEntry<Poco::Impl::ValueTypeId::BSON_MAX_KEY, Poco::BSON::MaxKey>>;

	static_assert(List::isValid(), "every type id belongs to one value type");

	friend class Poco::Dynamic::VarHolder;
};


} // namespace Impl


} // namespace Poco::Dynamic


#endif // Foundation_VarTypeIds_INCLUDED
