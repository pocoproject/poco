//
// ValueTypeId.h
//
// Library: Foundation
// Package: Core
// Module:  ValueTypeId
//
// Definition of the type ids by which Poco::Any and Poco::Dynamic::Var
// recognize the holders of POCO's own value types, and of their ranges.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_ValueTypeId_INCLUDED
#define Foundation_ValueTypeId_INCLUDED


#include "Poco/Foundation.h"


namespace Poco::Impl {


inline constexpr unsigned char TYPE_ID_OTHER = 0;
	/// The type id of every holder other than the holders of POCO's own
	/// value types, including an application's specialization: Var and
	/// Any recognize such a holder by its type() (see Placeholder::holderTypeId()).


inline constexpr unsigned char FOUNDATION_FIRST_TYPE_ID = 1;
	/// The first type id of Foundation's holders.


inline constexpr unsigned char FOUNDATION_LAST_TYPE_ID = 127;
	/// The last type id of Foundation's holders.


inline constexpr unsigned char JSON_FIRST_TYPE_ID = 128;
	/// The first type id of the Var holders of the JSON library.


inline constexpr unsigned char JSON_LAST_TYPE_ID = 159;
	/// The last type id of the Var holders of the JSON library.


inline constexpr unsigned char DATA_FIRST_TYPE_ID = 160;
	/// The first type id of the Var holders of the Data library.


inline constexpr unsigned char DATA_LAST_TYPE_ID = 191;
	/// The last type id of the Var holders of the Data library.


inline constexpr unsigned char RESERVED_FIRST_TYPE_ID = 192;
	/// The first of the reserved type ids.


inline constexpr unsigned char RESERVED_LAST_TYPE_ID = 255;
	/// The last of the reserved type ids.


enum class ValueTypeId: unsigned char
	/// The type ids of the value types of Foundation that Any or Var recognize
	/// by a type id (see ANY_TYPE_ID and Dynamic::Impl::VAR_TYPE_ID).
	///
	/// Type ids are compiled into applications. They are appended only, never
	/// reused or renumbered, and the ranges of the libraries do not change.
	/// The same rule applies to the type ids of the JSON and Data libraries.
{
	BOOLEAN = 1,
	CHAR = 2,
	SIGNED_CHAR = 3,
	UNSIGNED_CHAR = 4,
	WCHAR = 5,
	CHAR8 = 6,
	CHAR16 = 7,
	CHAR32 = 8,
	SHORT = 9,
	UNSIGNED_SHORT = 10,
	INT = 11,
	UNSIGNED_INT = 12,
	LONG = 13,
	UNSIGNED_LONG = 14,
	LONG_LONG = 15,
	UNSIGNED_LONG_LONG = 16,
	FLOAT = 17,
	DOUBLE = 18,
	LONG_DOUBLE = 19,
	STRING = 20,
	WSTRING = 21,
	U8STRING = 22,
	U16STRING = 23,
	U32STRING = 24,
	DATE_TIME = 25,
	LOCAL_DATE_TIME = 26,
	TIMESTAMP = 27,
	UUID = 28,
	UTF16_STRING = 29,
	VECTOR = 30,
	LIST = 31,
	DEQUE = 32,
	DYNAMIC_STRUCT = 33,
	INT_STRUCT = 34,
	ORDERED_DYNAMIC_STRUCT = 35,
	ORDERED_INT_STRUCT = 36,
	STRING_PAIR = 37,
	INT_PAIR = 38
};


static_assert(static_cast<unsigned char>(ValueTypeId::BOOLEAN) >= FOUNDATION_FIRST_TYPE_ID &&
	static_cast<unsigned char>(ValueTypeId::INT_PAIR) <= FOUNDATION_LAST_TYPE_ID,
	"the value types of Foundation must fit into its type id range");


} // namespace Poco::Impl


#endif // Foundation_ValueTypeId_INCLUDED
