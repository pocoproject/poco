//
// Pair.h
//
// Library: Foundation
// Package: Dynamic
// Module:  Pair
//
// Definition of the Pair class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Pair_INCLUDED
#define Foundation_Pair_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/VarHolder.h"
#include <type_traits>
#include <utility>


namespace Poco::Dynamic {


template <typename K>
class Pair
	/// Pair allows to define a pair of values.
{
public:
	using Data = typename std::pair<K, Var>;

	Pair(): _data()
		/// Creates an empty Pair
	{
	}

	Pair(const Pair& other) = default;
		/// Creates the Pair from another pair.

	Pair(Pair&& other) noexcept(std::is_nothrow_move_constructible_v<Data>) = default;
		/// Moves the other pair into the Pair.

	Pair(const Data& val): _data(val)
		/// Creates the Pair from the given value.
	{
	}

	template <typename T>
	Pair(const std::pair<K, T>& val): _data(std::make_pair(val.first, val.second))
		/// Creates Pair form standard pair.
	{
	}

	template <typename T>
	Pair(const K& first, const T& second): _data(std::make_pair(first, second))
		/// Creates pair from two values.
	{
	}

	virtual ~Pair() = default;
		/// Destroys the Pair.

	Pair& swap(Pair& other) noexcept
		/// Swaps the content of the two Pairs.
	{
		std::swap(_data, other._data);
		return *this;
	}

	Pair& operator = (const Pair& other) = default;
		/// Copy constructs Pair from another pair.

	Pair& operator = (Pair&& other) noexcept(std::is_nothrow_move_assignable_v<Data>) = default;
		/// Moves the other pair into the Pair.

	[[nodiscard]] inline const K& first() const
		/// Returns the first member of the pair.
	{
		return _data.first;
	}

	[[nodiscard]] inline const Var& second() const
		/// Returns the second member of the pair.
	{
		return _data.second;
	}

	[[nodiscard]] std::string toString()
	{
		std::string str;
		Var(*this).template convert<std::string>(str);
		return str;
	}

private:
	Data _data;
};


template <typename K>
class VarHolderImpl<Pair<K>>: public VarHolder
{
public:
	VarHolderImpl(const Pair<K>& val): _val(val)
	{
	}

	explicit VarHolderImpl(Pair<K>&& val) noexcept(std::is_nothrow_move_constructible_v<Pair<K>>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	[[nodiscard]] const std::type_info& type() const override
	{
		return typeid(Pair<K>);
	}

	void convert(Int8&) const override
	{
		throw BadCastException("Cannot cast Pair type to Int8");
	}

	void convert(Int16&) const override
	{
		throw BadCastException("Cannot cast Pair type to Int16");
	}

	void convert(Int32&) const override
	{
		throw BadCastException("Cannot cast Pair type to Int32");
	}

	void convert(Int64&) const override
	{
		throw BadCastException("Cannot cast Pair type to Int64");
	}

	void convert(UInt8&) const override
	{
		throw BadCastException("Cannot cast Pair type to UInt8");
	}

	void convert(UInt16&) const override
	{
		throw BadCastException("Cannot cast Pair type to UInt16");
	}

	void convert(UInt32&) const override
	{
		throw BadCastException("Cannot cast Pair type to UInt32");
	}

	void convert(UInt64&) const override
	{
		throw BadCastException("Cannot cast Pair type to UInt64");
	}

	void convert(bool&) const override
	{
		throw BadCastException("Cannot cast Pair type to bool");
	}

	void convert(float&) const override
	{
		throw BadCastException("Cannot cast Pair type to float");
	}

	void convert(double&) const override
	{
		throw BadCastException("Cannot cast Pair type to double");
	}

	void convert(char&) const override
	{
		throw BadCastException("Cannot cast Pair type to char");
	}

	void convert(std::string& val) const override;

	void convert(Poco::DateTime&) const override
	{
		throw BadCastException("Pair -> Poco::DateTime");
	}

	void convert(Poco::LocalDateTime&) const override
	{
		throw BadCastException("Pair -> Poco::LocalDateTime");
	}

	void convert(Poco::Timestamp&) const override
	{
		throw BadCastException("Pair -> Poco::Timestamp");
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder = nullptr) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Pair<K>& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isArray() const override
	{
		return false;
	}

	[[nodiscard]] bool isStruct() const override
	{
		return false;
	}

	[[nodiscard]] bool isInteger() const override
	{
		return false;
	}

	[[nodiscard]] bool isSigned() const override
	{
		return false;
	}

	[[nodiscard]] bool isNumeric() const override
	{
		return false;
	}

	[[nodiscard]] bool isString() const override
	{
		return false;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<Pair<K>>) override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool holdsAddress(const void* pAddress) const override
	{
		return &_val == pAddress || varHoldsAddress(_val.second(), pAddress);
	}

	[[nodiscard]] bool assignContainerFrom(const VarHolder& source) override
	{
		poco_assert_dbg (source.type() == type());
		_val = static_cast<const VarHolderImpl&>(source)._val;
		return true;
	}

private:
	Pair<K> _val;
};


template <typename K>
void VarHolderImpl<Pair<K>>::convert(std::string& val) const
{
	// Serialize in JSON format: equals an object
	// JSON format definition: { string ':' value } string:value pair n-times, sep. by ','
	val.append("{ ");
	const Var key(_val.first());
	Impl::appendJSONKey(val, key);
	val.append(": ");
	Impl::appendJSONValue(val, _val.second());
	val.append(" }");
}


} // namespace Poco::Dynamic


#endif // Foundation_Pair_INCLUDED
