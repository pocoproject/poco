//
// OrderedMap.h
//
// Library: Foundation
// Package: Core
// Module:  OrderedMap
//
// Definition of the OrderedMap class template.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_OrderedMap_INCLUDED
#define Foundation_OrderedMap_INCLUDED


#include "Poco/Foundation.h"


POCO_CHECK_MINMAX_MACROS

#include "Poco/ordered_map.h"
#include <cstddef>
#include <functional>
#include <string_view>


namespace Poco {


struct TransparentStringHash
	/// A hash of std::string keys that also takes std::string_view and
	/// const char*. Together with std::equal_to<>, it lets an OrderedMap
	/// or OrderedSet with std::string keys look up such keys without
	/// creating a std::string.
{
	using is_transparent = void;

	[[nodiscard]] std::size_t operator () (std::string_view key) const noexcept;
		/// Returns the hash of key, which equals the hash of a std::string
		/// with the same characters.
};


template<class Key,
		class T,
		class Hash = std::hash<Key>,
		class KeyEqual = std::equal_to<Key>,
		class Allocator = std::allocator<std::pair<Key, T>>,
		class ValueTypeContainer = std::deque<std::pair<Key, T>, Allocator>>
using OrderedMap = tsl::ordered_map<Key, T, Hash, KeyEqual, Allocator, ValueTypeContainer>;
	/// For documentation, see https://tessil.github.io/ordered-map/


//
// inlines
//
inline std::size_t TransparentStringHash::operator () (std::string_view key) const noexcept
{
	return std::hash<std::string_view>()(key);
}


} // namespace Poco


#endif // Foundation_OrderedMap_INCLUDED
