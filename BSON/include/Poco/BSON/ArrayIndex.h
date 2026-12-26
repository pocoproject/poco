//
// ArrayIndex.h
//
// Library: BSON
// Package: BSON
// Module:  ArrayIndex
//
// Definition of the ArrayIndex class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_ArrayIndex_INCLUDED
#define BSON_ArrayIndex_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/ElementName.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <string_view>


namespace Poco::BSON {


namespace Impl {
	// Used by the inline functions of the BSON headers: no part of the public interface.


inline constexpr std::size_t DECIMAL_BASE = 10;


[[nodiscard]] constexpr std::size_t decimalDigits(std::size_t value) noexcept
	/// Returns the number of decimal digits of value.
{
	std::size_t digits = 1;
	while (value >= DECIMAL_BASE)
	{
		value /= DECIMAL_BASE;
		++digits;
	}
	return digits;
}


[[nodiscard]] constexpr std::size_t indexDigitsBelow(std::size_t end) noexcept
	/// Returns the number of decimal digits of the indexes 0 to end - 1 together.
{
	// Every index has one digit, and one more for each power of ten from 10 on that it reaches.
	std::size_t digits = end;
	std::size_t power = DECIMAL_BASE;
	while (power < end)
	{
		digits += end - power;
		if (power > end / DECIMAL_BASE)
			break;
		power *= DECIMAL_BASE;
	}
	return digits;
}


[[nodiscard]] constexpr std::size_t indexNamesSize(std::size_t first, std::size_t count) noexcept
	/// Returns the size of the names of the indexes first to first + count - 1 with their terminators.
{
	return count + indexDigitsBelow(first + count) - indexDigitsBelow(first);
}


inline constexpr std::size_t ARRAY_INDEX_TABLE_SIZE = 1000;
inline constexpr std::size_t ARRAY_INDEX_TABLE_DIGITS = 3;
	/// The number of digits of the largest index in the table.

inline constexpr std::size_t ARRAY_INDEX_MAX_DIGITS = 20;
	/// The size of the digit buffer of an index beyond the table.
static_assert(std::numeric_limits<std::size_t>::digits10 + 1 <= ARRAY_INDEX_MAX_DIGITS,
	"the counter must hold every index that a std::size_t counts");


struct ArrayIndexName
	/// The name of an index in the table.
{
	std::array<char, ARRAY_INDEX_TABLE_DIGITS> digits;
	unsigned char length;
};


using ArrayIndexTable = std::array<ArrayIndexName, ARRAY_INDEX_TABLE_SIZE>;


[[nodiscard]] constexpr ArrayIndexTable makeArrayIndexTable() noexcept
	/// Returns the names of the indexes below ARRAY_INDEX_TABLE_SIZE.
{
	ArrayIndexTable table{};
	for (std::size_t index = 0; index < ARRAY_INDEX_TABLE_SIZE; ++index)
	{
		ArrayIndexName& entry = table[index];
		const std::size_t length = decimalDigits(index);
		std::size_t rest = index;
		for (std::size_t digit = length; digit > 0; --digit)
		{
			entry.digits[digit - 1] = static_cast<char>('0' + rest % 10);
			rest /= 10;
		}
		entry.length = static_cast<unsigned char>(length);
	}
	return table;
}


inline constexpr ArrayIndexTable ARRAY_INDEX_TABLE = makeArrayIndexTable();
	/// Inline, so that ArrayIndex::name() reads no data that the library exports.


} // namespace Impl


class ArrayIndex
	/// The names "0", "1", ... of the elements of an array, in order.
	/// Does not allocate.
	///
	/// This class is not thread safe.
{
public:
	ArrayIndex() = default;
		/// Creates the index 0, named "0".

	ArrayIndex(const ArrayIndex&) = default;
	ArrayIndex(ArrayIndex&&) noexcept = default;
	ArrayIndex& operator = (const ArrayIndex&) = default;
	ArrayIndex& operator = (ArrayIndex&&) noexcept = default;

	~ArrayIndex() = default;

	[[nodiscard]] constexpr std::string_view name() const noexcept;
		/// Returns the name of the current index. The view is valid until next() is called
		/// or the ArrayIndex is destroyed.

	[[nodiscard]] constexpr ElementName elementName() const noexcept;
		/// Returns name() as an ElementName, without a check. Valid as long as name().

	[[nodiscard]] constexpr std::size_t index() const noexcept;
		/// Returns the current index.

	constexpr void next() noexcept;
		/// Advances to the next index.

private:
	static constexpr std::string_view FIRST_COUNTED_NAME = "1000";
		// The name of the index Impl::ARRAY_INDEX_TABLE_SIZE, where counting starts.

	constexpr void count() noexcept;

	std::size_t _index = 0;
	std::array<char, Impl::ARRAY_INDEX_MAX_DIGITS> _digits{};
	std::size_t _length = 0;
};


//
// inlines
//
constexpr std::string_view ArrayIndex::name() const noexcept
{
	if (_index < Impl::ARRAY_INDEX_TABLE_SIZE)
	{
		const Impl::ArrayIndexName& entry = Impl::ARRAY_INDEX_TABLE[_index];
		return {entry.digits.data(), entry.length};
	}
	return {_digits.data(), _length};
}


constexpr ElementName ArrayIndex::elementName() const noexcept
{
	return Impl::uncheckedName(name());
}


constexpr std::size_t ArrayIndex::index() const noexcept
{
	return _index;
}


constexpr void ArrayIndex::next() noexcept
{
	++_index;
	if (_index == Impl::ARRAY_INDEX_TABLE_SIZE)
	{
		std::ranges::copy(FIRST_COUNTED_NAME, _digits.begin());
		_length = FIRST_COUNTED_NAME.size();
	}
	else if (_index > Impl::ARRAY_INDEX_TABLE_SIZE)
	{
		count();
	}
}


constexpr void ArrayIndex::count() noexcept
{
	for (std::size_t i = _length; i > 0; --i)
	{
		if (_digits[i - 1] != '9')
		{
			++_digits[i - 1];
			return;
		}
		_digits[i - 1] = '0';
	}
	// All digits were 9 and are 0 now: the number gains a leading 1.
	_digits[0] = '1';
	_digits[_length] = '0';
	++_length;
}


} // namespace Poco::BSON


#endif // BSON_ArrayIndex_INCLUDED
