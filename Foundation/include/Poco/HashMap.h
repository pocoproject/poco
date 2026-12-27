//
// HashMap.h
//
// Library: Foundation
// Package: Hashing
// Module:  HashMap
//
// Definition of the HashMap class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_HashMap_INCLUDED
#define Foundation_HashMap_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/LinearHashTable.h"
#include "Poco/Exception.h"
#include <utility>


namespace Poco {


template <class Key, class Value>
struct HashMapEntry
	/// This class template is used internally by HashMap.
{
	Key   first;
	Value second;

	HashMapEntry():
		first(),
		second()
	{
	}

	explicit HashMapEntry(const Key& key):
		first(key),
		second()
	{
	}

	HashMapEntry(const Key& key, const Value& value):
		first(key),
		second(value)
	{
	}

	[[nodiscard]] bool operator == (const HashMapEntry& entry) const
	{
		return first == entry.first;
	}

	[[nodiscard]] bool operator != (const HashMapEntry& entry) const
	{
		return first != entry.first;
	}
};


template <class HME, class KeyHashFunc>
struct HashMapEntryHash
	/// This class template is used internally by HashMap.
{
	[[nodiscard]] std::size_t operator () (const HME& entry) const
	{
		return _func(entry.first);
	}

private:
	KeyHashFunc _func;
};


template <class Key, class Mapped, class HashFunc = Hash<Key>>
class HashMap
	/// This class implements a map using a LinearHashTable.
	///
	/// A HashMap can be used just like a std::map.
{
public:
	using KeyType = Key;
	using MappedType = Mapped;
	using Reference = Mapped &;
	using ConstReference = const Mapped &;
	using Pointer = Mapped *;
	using ConstPointer = const Mapped *;

	using ValueType = HashMapEntry<Key, Mapped>;
	using PairType = std::pair<KeyType, MappedType>;

	using HashType = HashMapEntryHash<ValueType, HashFunc>;
	using HashTable = LinearHashTable<ValueType, HashType>;

	using Iterator = typename HashTable::Iterator;
	using ConstIterator = typename HashTable::ConstIterator;

	HashMap() = default;

	explicit HashMap(std::size_t initialReserve):
		_table(initialReserve)
		/// Creates the HashMap with room for initialReserve entries.
	{
	}

	HashMap& operator = (const HashMap& map)
		/// Assigns another HashMap.
	{
		HashMap tmp(map);
		swap(tmp);
		return *this;
	}

	void swap(HashMap& map) noexcept
		/// Swaps the HashMap with another one.
	{
		_table.swap(map._table);
	}

	[[nodiscard]] ConstIterator begin() const
	{
		return _table.begin();
	}

	[[nodiscard]] ConstIterator end() const
	{
		return _table.end();
	}

	[[nodiscard]] Iterator begin()
	{
		return _table.begin();
	}

	[[nodiscard]] Iterator end()
	{
		return _table.end();
	}

	[[nodiscard]] ConstIterator find(const KeyType& key) const
	{
		ValueType value(key);
		return _table.find(value);
	}

	[[nodiscard]] Iterator find(const KeyType& key)
	{
		ValueType value(key);
		return _table.find(value);
	}

	[[nodiscard]] std::size_t count(const KeyType& key) const
	{
		ValueType value(key);
		return _table.find(value) != _table.end() ? 1 : 0;
	}

	std::pair<Iterator, bool> insert(const PairType& pair)
	{
		ValueType value(pair.first, pair.second);
		return _table.insert(value);
	}

	std::pair<Iterator, bool> insert(const ValueType& value)
	{
		return _table.insert(value);
	}

	void erase(Iterator it)
	{
		_table.erase(it);
	}

	void erase(const KeyType& key)
	{
		Iterator it = find(key);
		_table.erase(it);
	}

	void clear()
	{
		_table.clear();
	}

	[[nodiscard]] std::size_t size() const
	{
		return _table.size();
	}

	[[nodiscard]] bool empty() const
	{
		return _table.empty();
	}

	[[nodiscard]] ConstReference operator [] (const KeyType& key) const
	{
		const ValueType value(key);
		ConstIterator it = _table.find(value);
		if (it != _table.end())
			return it->second;
		else
			throw NotFoundException();
	}

	[[nodiscard]] Reference operator [] (const KeyType& key)
	{
		ValueType value(key);
		std::pair<Iterator, bool> res = _table.insert(value);
		return res.first->second;
	}

private:
	HashTable _table;
};


} // namespace Poco


#endif // Foundation_HashMap_INCLUDED
