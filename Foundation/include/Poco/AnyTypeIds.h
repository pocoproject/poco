//
// AnyTypeIds.h
//
// Library: Foundation
// Package: Core
// Module:  AnyTypeIds
//
// Definition of the type ids of the value types that Poco::Any
// recognizes by a type id.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_AnyTypeIds_INCLUDED
#define Foundation_AnyTypeIds_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/ValueTypeId.h"
#include <string>


namespace Poco {


class DateTime;
class LocalDateTime;
class Timestamp;
class UUID;


} // namespace Poco


namespace Poco::Impl {


template <typename V>
inline constexpr unsigned char ANY_TYPE_ID = TYPE_ID_OTHER;
	/// The type id of the holder of Any for a value of type V (see ValueTypeId).
	/// It is internal to POCO: applications do not specialize it, Any recognizes
	/// the holders of other value types by type().


template <unsigned char TypeIdV>
struct AnyTypeOfId;
	/// Provides as Type the value type that has the type id TypeIdV in Any, so that
	/// a second value type with the same type id does not compile.


//
// Specializes ANY_TYPE_ID for the value type given after the type id, and
// AnyTypeOfId for the type id.
//
#define POCO_ANY_TYPE_ID(id, ...) \
	template <> \
	inline constexpr unsigned char ANY_TYPE_ID<__VA_ARGS__> = static_cast<unsigned char>(id); \
	template <> \
	struct AnyTypeOfId<static_cast<unsigned char>(id)> \
	{ \
		using Type = __VA_ARGS__; \
	}


POCO_ANY_TYPE_ID(ValueTypeId::BOOLEAN, bool);
POCO_ANY_TYPE_ID(ValueTypeId::CHAR, char);
POCO_ANY_TYPE_ID(ValueTypeId::SIGNED_CHAR, signed char);
POCO_ANY_TYPE_ID(ValueTypeId::UNSIGNED_CHAR, unsigned char);
POCO_ANY_TYPE_ID(ValueTypeId::WCHAR, wchar_t);
POCO_ANY_TYPE_ID(ValueTypeId::CHAR8, char8_t);
POCO_ANY_TYPE_ID(ValueTypeId::CHAR16, char16_t);
POCO_ANY_TYPE_ID(ValueTypeId::CHAR32, char32_t);
POCO_ANY_TYPE_ID(ValueTypeId::SHORT, short);
POCO_ANY_TYPE_ID(ValueTypeId::UNSIGNED_SHORT, unsigned short);
POCO_ANY_TYPE_ID(ValueTypeId::INT, int);
POCO_ANY_TYPE_ID(ValueTypeId::UNSIGNED_INT, unsigned);
POCO_ANY_TYPE_ID(ValueTypeId::LONG, long);
POCO_ANY_TYPE_ID(ValueTypeId::UNSIGNED_LONG, unsigned long);
POCO_ANY_TYPE_ID(ValueTypeId::LONG_LONG, long long);
POCO_ANY_TYPE_ID(ValueTypeId::UNSIGNED_LONG_LONG, unsigned long long);
POCO_ANY_TYPE_ID(ValueTypeId::FLOAT, float);
POCO_ANY_TYPE_ID(ValueTypeId::DOUBLE, double);
POCO_ANY_TYPE_ID(ValueTypeId::LONG_DOUBLE, long double);
POCO_ANY_TYPE_ID(ValueTypeId::STRING, std::string);
POCO_ANY_TYPE_ID(ValueTypeId::WSTRING, std::wstring);
POCO_ANY_TYPE_ID(ValueTypeId::U8STRING, std::u8string);
POCO_ANY_TYPE_ID(ValueTypeId::U16STRING, std::u16string);
POCO_ANY_TYPE_ID(ValueTypeId::U32STRING, std::u32string);
POCO_ANY_TYPE_ID(ValueTypeId::DATE_TIME, DateTime);
POCO_ANY_TYPE_ID(ValueTypeId::LOCAL_DATE_TIME, LocalDateTime);
POCO_ANY_TYPE_ID(ValueTypeId::TIMESTAMP, Timestamp);
POCO_ANY_TYPE_ID(ValueTypeId::UUID, UUID);


#undef POCO_ANY_TYPE_ID


} // namespace Poco::Impl


#endif // Foundation_AnyTypeIds_INCLUDED
