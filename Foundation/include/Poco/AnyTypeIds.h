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


class Any;
class DateTime;
class LocalDateTime;
class Timestamp;
class UUID;


} // namespace Poco


namespace Poco::Impl {


class AnyTypeIds
	/// The type ids of the value types whose holders Any recognizes by a type id.
	/// Only POCO assigns them.
{
public:
	AnyTypeIds() = delete;

private:
	using List = TypeIdList<
		TypeIdEntry<ValueTypeId::BOOLEAN, bool>,
		TypeIdEntry<ValueTypeId::CHAR, char>,
		TypeIdEntry<ValueTypeId::SIGNED_CHAR, signed char>,
		TypeIdEntry<ValueTypeId::UNSIGNED_CHAR, unsigned char>,
		TypeIdEntry<ValueTypeId::WCHAR, wchar_t>,
#ifdef __cpp_char8_t
		TypeIdEntry<ValueTypeId::CHAR8, char8_t>,
#endif
		TypeIdEntry<ValueTypeId::CHAR16, char16_t>,
		TypeIdEntry<ValueTypeId::CHAR32, char32_t>,
		TypeIdEntry<ValueTypeId::SHORT, short>,
		TypeIdEntry<ValueTypeId::UNSIGNED_SHORT, unsigned short>,
		TypeIdEntry<ValueTypeId::INT, int>,
		TypeIdEntry<ValueTypeId::UNSIGNED_INT, unsigned>,
		TypeIdEntry<ValueTypeId::LONG, long>,
		TypeIdEntry<ValueTypeId::UNSIGNED_LONG, unsigned long>,
		TypeIdEntry<ValueTypeId::LONG_LONG, long long>,
		TypeIdEntry<ValueTypeId::UNSIGNED_LONG_LONG, unsigned long long>,
		TypeIdEntry<ValueTypeId::FLOAT, float>,
		TypeIdEntry<ValueTypeId::DOUBLE, double>,
		TypeIdEntry<ValueTypeId::LONG_DOUBLE, long double>,
		TypeIdEntry<ValueTypeId::STRING, std::string>,
		TypeIdEntry<ValueTypeId::WSTRING, std::wstring>,
#ifdef __cpp_char8_t
		TypeIdEntry<ValueTypeId::U8STRING, std::u8string>,
#endif
		TypeIdEntry<ValueTypeId::U16STRING, std::u16string>,
		TypeIdEntry<ValueTypeId::U32STRING, std::u32string>,
		TypeIdEntry<ValueTypeId::DATE_TIME, DateTime>,
		TypeIdEntry<ValueTypeId::LOCAL_DATE_TIME, LocalDateTime>,
		TypeIdEntry<ValueTypeId::TIMESTAMP, Timestamp>,
		TypeIdEntry<ValueTypeId::UUID, UUID>>;

	static_assert(List::isValid(), "every type id belongs to one value type");

	friend class Poco::Any;
};


} // namespace Poco::Impl


#endif // Foundation_AnyTypeIds_INCLUDED
