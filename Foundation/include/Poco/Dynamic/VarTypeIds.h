//
// VarTypeIds.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarTypeIds
//
// Definition of the type ids of the value types of Foundation,
// which Var recognizes by a type id.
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


namespace Poco::Dynamic {


class Var;

template <typename K, typename M, typename S>
class Struct;

template <typename K>
class Pair;


namespace Impl {


template <typename V>
inline constexpr unsigned char VAR_TYPE_ID = Poco::Impl::TYPE_ID_OTHER;
	/// The type id of VarHolderImpl<V>, specialized with POCO_VAR_TYPE_ID next to the
	/// holders of POCO's own value types (see Poco::Impl::ValueTypeId and
	/// VarHolder::holderTypeId()). It is internal to POCO: applications do not
	/// specialize it, Var recognizes their holders by type().


template <unsigned char TypeIdV>
struct VarTypeOfId;
	/// Provides as Type the value type that has the type id TypeIdV in Var, so that
	/// a second value type with the same type id does not compile.


//
// Specializes VAR_TYPE_ID for the value type given after the type id, and
// VarTypeOfId for the type id, in the namespace Poco::Dynamic::Impl.
// Only for the value types of POCO.
//
#define POCO_VAR_TYPE_ID(id, ...) \
	template <> \
	inline constexpr unsigned char VAR_TYPE_ID<__VA_ARGS__> = static_cast<unsigned char>(id); \
	template <> \
	struct VarTypeOfId<static_cast<unsigned char>(id)> \
	{ \
		using Type = __VA_ARGS__; \
	}


POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::BOOLEAN, bool);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::CHAR, char);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::SIGNED_CHAR, signed char);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UNSIGNED_CHAR, unsigned char);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::SHORT, short);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UNSIGNED_SHORT, unsigned short);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::INT, int);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UNSIGNED_INT, unsigned);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::LONG, long);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UNSIGNED_LONG, unsigned long);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::LONG_LONG, long long);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UNSIGNED_LONG_LONG, unsigned long long);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::FLOAT, float);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::DOUBLE, double);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::LONG_DOUBLE, long double);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::STRING, std::string);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UTF16_STRING, UTF16String);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::DATE_TIME, DateTime);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::LOCAL_DATE_TIME, LocalDateTime);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::TIMESTAMP, Timestamp);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::UUID, UUID);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::VECTOR, std::vector<Var>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::LIST, std::list<Var>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::DEQUE, std::deque<Var>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::DYNAMIC_STRUCT, Struct<std::string, std::map<std::string, Var, std::less<>>, std::set<std::string, std::less<>>>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::INT_STRUCT, Struct<int, std::map<int, Var, std::less<>>, std::set<int, std::less<>>>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::STRING_PAIR, Pair<std::string>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::INT_PAIR, Pair<int>);


} // namespace Impl


} // namespace Poco::Dynamic


#endif // Foundation_VarTypeIds_INCLUDED
