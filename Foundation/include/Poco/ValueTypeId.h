//
// ValueTypeId.h
//
// Library: Foundation
// Package: Core
// Module:  ValueTypeId
//
// Definition of the type ids by which Poco::Any and Poco::Dynamic::Var
// recognize the holders of POCO's own value types.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_ValueTypeId_INCLUDED
#define Foundation_ValueTypeId_INCLUDED


#include "Poco/Foundation.h"
#include <type_traits>


namespace Poco::Impl {


inline constexpr unsigned char TYPE_ID_OTHER = 0;
	/// The type id of every holder other than the holders of POCO's own
	/// value types, including an application's specialization: Var and
	/// Any recognize such a holder by its type() (see Placeholder::holderTypeId()).


enum class ValueTypeId: unsigned char
	/// The type ids of the value types that Any or Var recognize by a type id
	/// (see AnyTypeIds and Dynamic::Impl::VarTypeIds).
	///
	/// Type ids are compiled into applications. They are appended only, never
	/// reused or renumbered.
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
	ORDERED_DYNAMIC_STRUCT = 35, /// unused, never reused
	ORDERED_INT_STRUCT = 36,     /// unused, never reused
	STRING_PAIR = 37,
	INT_PAIR = 38,
	JSON_ARRAY_PTR = 128,
	JSON_ARRAY = 129,
	JSON_OBJECT_PTR = 130,
	JSON_OBJECT = 131,
	DATA_DATE = 160,
	DATA_TIME = 161,
	DATA_BLOB = 162,
	DATA_CLOB = 163,
	BSON_OBJECT_ID = 192,
	BSON_BINARY = 193,
	BSON_DECIMAL128 = 194,
	BSON_TIMESTAMP = 195,
	BSON_REGULAR_EXPRESSION = 196,
	BSON_JAVASCRIPT_CODE = 197,
	BSON_MIN_KEY = 198,
	BSON_MAX_KEY = 199
};


template <ValueTypeId IdV, typename V>
struct TypeIdEntry
	/// An entry of a TypeIdList: the type id IdV of the value type V.
{
	static constexpr unsigned char ID = static_cast<unsigned char>(IdV);
		/// The type id.

	using Type = V;
		/// The value type.
};


template <typename... Entries>
struct TypeIdList
	/// A list of TypeIdEntry, which gives the type id of a value type.
{
	TypeIdList() = delete;

	template <typename V>
	[[nodiscard]] static constexpr unsigned char idOf() noexcept;
		/// Returns the id of the entry for V, or TYPE_ID_OTHER if there is none.

	[[nodiscard]] static constexpr bool isValid() noexcept;
		/// Returns true if no id is TYPE_ID_OTHER and both the ids and the types
		/// are pairwise distinct.
};


//
// inlines
//
template <typename... Entries>
template <typename V>
constexpr unsigned char TypeIdList<Entries...>::idOf() noexcept
{
	unsigned char id = TYPE_ID_OTHER;
	((id = std::is_same_v<V, typename Entries::Type> ? Entries::ID : id), ...);
	return id;
}


template <typename... Entries>
constexpr bool TypeIdList<Entries...>::isValid() noexcept
{
	// The number of entries with the id or the type of Entry, Entry included.
	constexpr auto sharing = []<typename Entry>()
		{
			return (static_cast<int>(Entries::ID == Entry::ID || std::is_same_v<typename Entries::Type, typename Entry::Type>) + ...);
		};
	return ((Entries::ID != TYPE_ID_OTHER && sharing.template operator()<Entries>() == 1) && ...);
}


} // namespace Poco::Impl


#endif // Foundation_ValueTypeId_INCLUDED
