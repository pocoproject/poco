//
// Struct.h
//
// Library: Foundation
// Package: Dynamic
// Module:  Struct
//
// Definition of the Struct class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Struct_INCLUDED
#define Foundation_Struct_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/VarHolder.h"
#include "Poco/SharedPtr.h"
#include "Poco/OrderedMap.h"
#include "Poco/OrderedSet.h"
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <string_view>
#include <type_traits>
#include <utility>


namespace Poco::Dynamic {


namespace Impl {


template <typename S, typename I = typename S::ConstIterator>
void structToJSON(const S& data, std::string& val, bool wrap = true)
	/// Appends data to val as a JSON object (see structToString()).
{
	val.append("{ ");
	I it = data.begin();
	I itEnd = data.end();
	if (!data.empty())
	{
		appendJSONMember(val, it->first, it->second, wrap);
		++it;
	}
	for (; it != itEnd; ++it)
	{
		val.append(", ");
		appendJSONMember(val, it->first, it->second, wrap);
	}
	val.append(" }");
}


template <typename M>
concept FindsByStringView = requires (const M& data, std::string_view name) { data.find(name); };
	/// True if the container M finds a key by std::string_view without creating a std::string.


template <typename M>
inline constexpr bool FIND_BEFORE_TRY_EMPLACE = false;
	/// True for the containers for which tryEmplace() calls find() before try_emplace().


#if defined(_LIBCPP_VERSION)
template <typename... A>
inline constexpr bool FIND_BEFORE_TRY_EMPLACE<std::map<A...>> = true;
#endif


class MemberName
	/// The name parameter of the lookup functions of a Struct whose container
	/// finds std::string keys by std::string_view (see Struct::LookupKey).
	/// It converts implicitly from a string, which it views, and from a type
	/// that converts only to std::string, such as a Var.
{
public:
	template <typename N> requires std::is_convertible_v<const N&, std::string_view>
	MemberName(const N& name) noexcept;
		/// Creates the MemberName viewing name.

	template <typename N> requires (!std::is_convertible_v<const N&, std::string_view> && std::is_convertible_v<const N&, std::string>)
	MemberName(const N& name, std::string&& storage = std::string());
		/// Creates the MemberName viewing the conversion of name to std::string,
		/// which is stored in storage.

	MemberName(const Var& name, std::string&& storage = std::string());
		/// Creates the MemberName viewing the conversion of name to std::string,
		/// which is stored in storage. Not a template, so that it is preferred
		/// over the conversion operator template of Var.

	MemberName() = delete;
	MemberName(const MemberName& other) = default;
	MemberName(MemberName&& other) noexcept = default;
	~MemberName() = default;
	MemberName& operator = (const MemberName& other) = default;
	MemberName& operator = (MemberName&& other) noexcept = default;

	[[nodiscard]] std::string_view view() const noexcept;
		/// Returns the name.

private:
	std::string_view _view;
};


//
// inlines
//
template <typename N> requires std::is_convertible_v<const N&, std::string_view>
inline MemberName::MemberName(const N& name) noexcept:
	_view(name)
{
}


template <typename N> requires (!std::is_convertible_v<const N&, std::string_view> && std::is_convertible_v<const N&, std::string>)
inline MemberName::MemberName(const N& name, std::string&& storage):
	// The default argument lives until the end of the full-expression of the lookup call.
	_view(storage = static_cast<std::string>(name))
{
}


inline MemberName::MemberName(const Var& name, std::string&& storage):
	// The default argument lives until the end of the full-expression of the lookup call.
	_view(storage = name.convert<std::string>())
{
}


inline std::string_view MemberName::view() const noexcept
{
	return _view;
}


} // namespace Impl


template <typename S, typename I = typename S::ConstIterator>
[[nodiscard]] std::string structToString(const S& data, bool wrap = true)
	/// Utility function for converting DynamicStruct to std::string.
	/// Set wrap to false in order to prevent string values wrapping
	/// (useful to prevent JSON fragments from being treated as strings).
{
	std::string val;
	Impl::structToJSON<S, I>(data, val, wrap);
	return val;
}


namespace Impl {


template <typename M>
inline constexpr bool ASSIGNS_MAP_IN_PLACE = false;
	/// True for a map type whose copy assignment leaves a valid map if copying an element throws.


template <typename K, typename T, typename C, typename A>
inline constexpr bool ASSIGNS_MAP_IN_PLACE<std::map<K, T, C, A>> = true;


} // namespace Impl


template <typename K, typename M = std::map<K, Var, std::less<>>, typename S = std::set<K, std::less<>>>
class Struct
	/// Struct allows to define a named collection of Var objects.
	///
	/// Inserting into or erasing from a Struct whose container keeps the
	/// insertion order (OrderedDynamicStruct) invalidates all references,
	/// pointers and iterators to its members; with std::map, only those
	/// to an erased member become invalid. The iterators of such a Struct
	/// give mutable access to a member's value through value()
	/// (it.value() = 1), as their pairs are const.
{
public:
	using Data = M;
	using NameSet = S;
	using Iterator = typename Data::iterator;
	using ConstIterator = typename Data::const_iterator;
	using ValueType = typename Data::value_type;
	using SizeType = typename Data::size_type;
	using InsRetVal = typename std::pair<typename Struct<K, M, S>::Iterator, bool>;
	using Ptr = typename Poco::SharedPtr<Struct<K, M, S>>;
	using LookupKey = std::conditional_t<std::is_same_v<K, std::string> && Impl::FindsByStringView<Data>,
		Impl::MemberName, const K&>;
		/// The key parameter of the lookup functions: Impl::MemberName if the
		/// container compares string keys with std::string_view, so that a lookup by
		/// std::string_view or const char* creates no std::string.

	Struct(): _data()
		/// Creates an empty Struct
	{
	}

	Struct(const Data& val): _data(val)
		/// Creates the Struct from the given value.
	{
	}

	Struct(Data&& val) noexcept(std::is_nothrow_move_constructible_v<Data>): _data(std::move(val))
		/// Creates the Struct from the given value, whose members are moved.
	{
	}

	Struct(std::initializer_list<ValueType> members): _data(members)
		/// Creates the Struct from name/value pairs, also from a single pair:
		/// DynamicStruct s = {{"name", "value"}}. Of pairs with the same name,
		/// the first one is kept.
	{
	}

	template <typename T>
	Struct(const std::map<K, T>& val)
	{
		assignMap(val);
	}

	template <typename T>
	Struct(const OrderedMap<K, T>& val)
	{
		assignMap(val);
	}

	Struct(const Struct& other) = default;
		/// Creates the Struct from another Struct.

	Struct(Struct&& other) noexcept(std::is_nothrow_move_constructible_v<Data>) = default;
		/// Moves the members of the other Struct into the Struct.

	virtual ~Struct() = default;
		/// Destroys the Struct.

	Struct& operator = (const Struct& other)
		/// Assigns the members of another Struct. If copying a member throws,
		/// a Struct backed by std::map is valid with unspecified members, any
		/// other is unchanged.
	{
		if (this != &other)
		{
			if constexpr (Impl::ASSIGNS_MAP_IN_PLACE<Data>)
			{
				_data = other._data;
			}
			else
			{
				Data copy(other._data);
				_data.swap(copy);
			}
		}
		return *this;
	}

	Struct& operator = (Struct&& other) noexcept(std::is_nothrow_move_assignable_v<Data>) = default;
		/// Moves the members of the other Struct into the Struct.

	[[nodiscard]] inline Var& operator [] (const K& name)
		/// Returns the Var with the given name, creates an entry if not found.
	{
		return _data[name];
	}

	[[nodiscard]] inline Var& operator [] (K&& name)
		/// Returns the Var with the given name, creates an entry with the
		/// moved name if not found.
	{
		return _data[std::move(name)];
	}

	template <typename N> requires (std::is_same_v<K, std::string> && !std::is_convertible_v<const N&, K> &&
		std::is_convertible_v<const N&, std::string_view>)
	[[nodiscard]] Var& operator [] (const N& name)
		/// Returns the Var with the given name, such as a std::string_view, which does
		/// not convert implicitly to K; creates an entry if not found.
	{
		const std::string_view view(name);
		if constexpr (std::is_same_v<LookupKey, Impl::MemberName>)
		{
			// Only a member that must be inserted needs the name as a std::string.
			// The pairs of an ordered struct's iterator are const, its values are not.
			if (const auto it = _data.find(view); it != _data.end()) return const_cast<Var&>(it->second);
		}
		return _data[std::string(view)];
	}

	[[nodiscard]] const Var& operator [] (LookupKey name) const
		/// Returns the Var with the given name, throws a
		/// NotFoundException if the data member is not found.
	{
		return at(name);
	}

	[[nodiscard]] Var& at(LookupKey name)
		/// Returns the Var with the given name without inserting it; throws a
		/// NotFoundException naming the member if it is not found.
	{
		return const_cast<Var&>(std::as_const(*this).at(name));
	}

	[[nodiscard]] const Var& at(LookupKey name) const
		/// Returns the Var with the given name, throws a
		/// NotFoundException naming the member if it is not found.
	{
		const auto it = _data.find(keyOf(name));
		if (it == _data.end()) throwNotFound(name);
		return it->second;
	}

	[[nodiscard]] inline bool contains(LookupKey name) const
		/// Returns true if the Struct contains a member with the given name.
	{
		return _data.contains(keyOf(name));
	}

	[[nodiscard]] inline Iterator find(LookupKey name)
		/// Returns an iterator, pointing to the <name,Var> pair containing
		/// the element, or it returns end() if the member was not found
	{
		return _data.find(keyOf(name));
	}

	[[nodiscard]] inline ConstIterator find(LookupKey name) const
		/// Returns a const iterator, pointing to the <name,Var> pair containing
		/// the element, or it returns end() if the member was not found
	{
		return _data.find(keyOf(name));
	}

	[[nodiscard]] inline Iterator end()
		/// Returns the end iterator for the Struct
	{
		return _data.end();
	}

	[[nodiscard]] inline ConstIterator end() const
		/// Returns the end const iterator for the Struct
	{
		return _data.end();
	}

	[[nodiscard]] inline Iterator begin()
		/// Returns the begin iterator for the Struct
	{
		return _data.begin();
	}

	[[nodiscard]] inline ConstIterator begin() const
		/// Returns the begin const iterator for the Struct
	{
		return _data.begin();
	}

	template <typename T>
	inline InsRetVal insert(K key, T&& value)
		/// Inserts a <name, Var> pair into the Struct,
		/// returns a pair containing the iterator and a boolean which
		/// indicates success or not (is true, when insert succeeded, false,
		/// when already another element was present, in this case Iterator
		/// points to that other element)
		///
		/// An rvalue value is moved into the Struct.
	{
		return _data.try_emplace(std::move(key), std::forward<T>(value));
	}

	inline InsRetVal insert(const ValueType& aPair)
		/// Inserts a <name, Var> pair into the Struct,
		/// returns a pair containing the iterator and a boolean which
		/// indicates success or not (is true, when insert succeeded, false,
		/// when already another element was present, in this case Iterator
		/// points to that other element)
	{
		return _data.insert(aPair);
	}

	inline InsRetVal insert(ValueType&& aPair)
		/// Moves a <name, Var> pair into the Struct, like insert(const ValueType&).
	{
		return _data.insert(std::move(aPair));
	}

	template <typename... Args>
	inline InsRetVal tryEmplace(const K& key, Args&&... args)
		/// Inserts a member with the given name whose Var is constructed
		/// from args, if the Struct has no member with that name.
		/// Returns the iterator to the member with the name and true
		/// if it was inserted; args are not used and the name is not copied if it was not.
	{
		if constexpr (Impl::FIND_BEFORE_TRY_EMPLACE<Data>)
		{
			if (const auto it = _data.find(key); it != _data.end()) return {it, false};
		}
		return _data.try_emplace(key, std::forward<Args>(args)...);
	}

	template <typename... Args>
	inline InsRetVal tryEmplace(K&& key, Args&&... args)
		/// Like tryEmplace(const K&, Args&&...), but moves the name
		/// into the Struct if the member is inserted.
	{
		if constexpr (Impl::FIND_BEFORE_TRY_EMPLACE<Data>)
		{
			if (const auto it = _data.find(key); it != _data.end()) return {it, false};
		}
		return _data.try_emplace(std::move(key), std::forward<Args>(args)...);
	}

	template <typename T>
	inline InsRetVal insertOrAssign(const K& key, T&& value)
		/// Inserts a member with the given name and value, or assigns
		/// the value to the existing member with that name, whose name
		/// is not copied then.
		/// Returns the iterator to the member and true if it was inserted.
	{
		return _data.insert_or_assign(key, std::forward<T>(value));
	}

	template <typename T>
	inline InsRetVal insertOrAssign(K&& key, T&& value)
		/// Like insertOrAssign(const K&, T&&), but moves the name
		/// into the Struct if the member is inserted.
	{
		return _data.insert_or_assign(std::move(key), std::forward<T>(value));
	}

	inline SizeType erase(const K& key)
		/// Erases the element if found, returns number of elements deleted
	{
		return _data.erase(key);
	}

	template <typename I> requires (std::is_same_v<I, Iterator> || std::is_same_v<I, ConstIterator>)
	inline Iterator erase(I it)
		/// Erases the element at the given position and returns
		/// the iterator to the element that followed it.
		/// A template, so that a name that converts to an iterator, such as a Var, erases by name.
	{
		return _data.erase(it);
	}

	template <typename P>
	inline SizeType eraseIf(P predicate)
		/// Erases every element for which predicate(const ValueType&)
		/// returns true, in one pass, and returns the number of
		/// elements erased.
	{
		return erase_if(_data, std::move(predicate));
	}

	inline void clear()
		/// Remove all elements from the struct
	{
		_data.clear();
	}

	inline void swap(Struct& other) noexcept
		/// Swap content of Struct with another Struct
	{
		_data.swap(other._data);
	}

	[[nodiscard]] inline bool empty() const
		/// Returns true if the Struct doesn't contain any members
	{
		return _data.empty();
	}

	[[nodiscard]] SizeType size() const
		/// Returns the number of members the Struct contains
	{
		return _data.size();
	}

	[[nodiscard]] inline NameSet members() const
		/// Returns a sorted collection containing all member names
	{
		NameSet keys;
		ConstIterator it = begin();
		ConstIterator itEnd = end();
		for (; it != itEnd; ++it) keys.insert(it->first);
		return keys;
	}

	[[nodiscard]] inline Var getVar(const K& key) const
		/// Returns the var value of the element with the given name.
		/// Throws a NotFoundException naming the key if the key does not exist.
	{
		return at(key);
	}

	template <typename DefT = Var>
	[[nodiscard]] inline Var getVar(const K& key, const DefT& defaultValue) const
		/// Returns the var value of the element with the given name.
		/// or defaultValue if none is found.
	{
		ConstIterator it = find(key);
		if (it == end())
		{
			return defaultValue;
		}
		return it->second;
	}

	[[nodiscard]] std::string toString(bool wrap = true) const
		/// Returns the DynamicStruct as string.
		///
		/// To prevent unwanted string wrapping
		/// (eg. when a value is JSON string),
		/// `wrap` should be false. Note, however,
		/// that wrap argument is of a limited utility
		/// because it applies to the entire Struct,
		/// so it should not be relied on when mixed content
		/// (ie. plain string, which should be wrapped,
		/// and JSON-as-string entries, which shouldn't)
		/// is held.
	{
		return structToString<Data, ConstIterator>(_data, wrap);
	}

private:
	template <typename T>
	void assignMap(const T& map)
	{
		using MapConstIterator = typename T::const_iterator;

		MapConstIterator it = map.begin();
		MapConstIterator end = map.end();
		for (; it != end; ++it) _data.insert(ValueType(it->first, Var(it->second)));
	}

	[[nodiscard]] static decltype(auto) keyOf(LookupKey name) noexcept
		/// Returns the key by which the container finds name.
	{
		if constexpr (std::is_same_v<LookupKey, Impl::MemberName>)
			return name.view();
		else
			return name;
	}

	[[noreturn]] static void throwNotFound(LookupKey name)
	{
		if constexpr (std::is_same_v<K, std::string>)
			throw NotFoundException(std::string(keyOf(name)));
		else
			throw NotFoundException(Var(name).toString());
	}

	Data _data;
};


namespace Impl {


// Not in VarTypeIds.h, which would then include the OrderedMap and OrderedSet headers for every user of Var.
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::ORDERED_DYNAMIC_STRUCT,
	Struct<std::string, Poco::OrderedMap<std::string, Var, TransparentStringHash, std::equal_to<>>, Poco::OrderedSet<std::string>>);
POCO_VAR_TYPE_ID(Poco::Impl::ValueTypeId::ORDERED_INT_STRUCT, Struct<int, OrderedMap<int, Var>, OrderedSet<int>>);


template <typename M>
inline constexpr bool IS_ORDERED_MAP = false;
	/// True for a container that keeps its members in insertion order (OrderedMap).


template <typename... Args>
inline constexpr bool IS_ORDERED_MAP<tsl::ordered_map<Args...>> = true;


template <typename K>
[[nodiscard]] K keyOfIndex(std::size_t index)
	/// Returns the index that Var::operator [] passes to the holder of a struct as a key.
	/// Throws a RangeException if it does not fit into the integer key type K.
{
	if (!std::in_range<K>(index)) throw RangeException("Struct key out of range");
	return static_cast<K>(index);
}


} // namespace Impl


template <typename K, typename M, typename S>
class VarHolderImpl<Struct<K, M, S>>: public VarHolder
{
public:
	using KeyType = K;
	using MapType = M;
	using SetType = S;
	using ValueType = Struct<KeyType, MapType, SetType>;

	static constexpr bool TRANSPARENT_LOOKUP = std::is_same_v<typename ValueType::LookupKey, Impl::MemberName>;
		/// True if the struct finds members by std::string_view without building a std::string.

	explicit VarHolderImpl(const ValueType& val): _val(val)
	{
	}

	explicit VarHolderImpl(ValueType&& val) noexcept(std::is_nothrow_move_constructible_v<ValueType>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	[[nodiscard]] const std::type_info& type() const override
	{
		return typeid(ValueType);
	}

	void convert(std::string& val) const override
	{
		val = structToString(_val);
	}

	void appendJSON(std::string& json) const override
	{
		Impl::structToJSON(_val, json);
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const ValueType& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isStruct() const override
	{
		return true;
	}

	[[nodiscard]] bool isOrdered() const override
	{
		return Impl::IS_ORDERED_MAP<MapType>;
	}

	[[nodiscard]] std::size_t size() const override
	{
		return _val.size();
	}

protected:
	[[nodiscard]] Var& at(std::size_t index) override
	{
		if constexpr (std::is_same_v<KeyType, int>)
			return _val[Impl::keyOfIndex<KeyType>(index)];
		else
			return VarHolder::at(index);
	}

	[[nodiscard]] const Var& at(std::size_t index) const override
	{
		if constexpr (std::is_same_v<KeyType, int>)
			return _val[Impl::keyOfIndex<KeyType>(index)];
		else
			return VarHolder::at(index);
	}

	[[nodiscard]] Var& at(std::string_view name) override
	{
		if constexpr (std::is_same_v<KeyType, std::string>)
			return _val[name];
		else
			return VarHolder::at(name);
	}

	[[nodiscard]] const Var& at(std::string_view name) const override
	{
		if constexpr (std::is_same_v<KeyType, std::string> && TRANSPARENT_LOOKUP)
			return _val.at(name);
		else if constexpr (std::is_same_v<KeyType, std::string>)
			return _val.at(std::string(name));
		else
			return VarHolder::at(name);
	}

	void moveCursor(Impl::ElementCursor& cursor, std::size_t position) const override
	{
		Impl::moveCursor(_val, cursor, position);
	}

	using VarHolder::element;

	[[nodiscard]] const Var* element(const Impl::ElementCursor& cursor, std::size_t position) const override
	{
		return (position < _val.size()) ? &Impl::cursorIterator(_val, cursor, position)->second : nullptr;
	}

	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<ValueType>) override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool holdsAddress(const void* pAddress) const override
	{
		return &_val == pAddress || containerHoldsAddress(_val, pAddress);
	}

	[[nodiscard]] bool assignContainerFrom(const VarHolder& source) override
	{
		poco_assert_dbg (source.type() == type());
		_val = static_cast<const VarHolderImpl&>(source)._val;
		return true;
	}

private:
	ValueType _val;
};


} // namespace Poco::Dynamic


namespace Poco {


using DynamicStruct = Dynamic::Struct<std::string>;
using OrderedDynamicStruct = Dynamic::Struct<std::string, Poco::OrderedMap<std::string, Dynamic::Var, TransparentStringHash, std::equal_to<>>, Poco::OrderedSet<std::string>>;


} // namespace Poco


#include "Poco/Dynamic/StructInstantiations.h"


#endif // Foundation_Struct_INCLUDED
