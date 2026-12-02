//
// VarHolder.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarHolder
//
// Definition of the VarHolder class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_VarHolder_INCLUDED
#define Foundation_VarHolder_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Types.h"
#include "Poco/NumberParser.h"
#include "Poco/DateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/LocalDateTime.h"
#include "Poco/JSONString.h"
#include "Poco/UTFString.h"
#include "Poco/UUID.h"
#include "Poco/Placeholder.h"
#include "Poco/ValueTypeId.h"
#include "Poco/Dynamic/VarTypeIds.h"
#include "Poco/Exception.h"
#include <vector>
#include <list>
#include <deque>
#include <map>
#include <set>
#include <functional>
#include <typeinfo>
#include <type_traits>
#include <limits>
#include <cmath>
#include <cstdint>
#include <array>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>


POCO_CHECK_MINMAX_MACROS


namespace Poco::Dynamic {


class Var;

template <typename T>
class VarHolderImpl;

template <typename K, typename M, typename S>
class Struct;

template <typename K>
class Pair;


namespace Impl {


class VarPosition;


[[nodiscard]] bool Foundation_API isJSONString(const Var& any);
	/// Returns true for values that should be JSON-formatted as string.


void Foundation_API appendJSONKey(std::string& val, const Var& any);
	/// Converts the any to a JSON key (i.e. wraps it into double quotes
	/// regardless of the underlying type) and appends it to val.


void Foundation_API appendJSONString(std::string& val, const Var& any);
	/// Converts the any to a JSON string (i.e. wraps it into double quotes)
	/// regardless of the underlying type) and appends it to val.


void Foundation_API appendJSONValue(std::string& val, const Var& any, bool wrap = true);
	/// Converts the any to a JSON value (if underlying type qualifies
	/// as string - see isJSONString() - it is wrapped into double quotes)
	/// and appends it to val.
	/// Wrapping can be prevented (useful for appending JSON fragments) by setting
	/// the wrap argument to false.


template <typename C>
void containerToJSON(C& cont, std::string& val)
{
	// Serialize in JSON format. Note: although this is a vector<T>, the code only
	// supports vector<Var>. Total specialization is not possible
	// because of the cyclic dependency between Var and VarHolder

	// JSON format definition: [ n times: elem ',' ], no ',' for last elem
	val.append("[ ");
	typename C::const_iterator it = cont.begin();
	typename C::const_iterator itEnd = cont.end();
	if (!cont.empty())
	{
		appendJSONValue(val, *it);
		++it;
	}
	for (; it != itEnd; ++it)
	{
		val.append(", ");
		appendJSONValue(val, *it);
	}
	val.append(" ]");
}


template <typename K>
void appendJSONMember(std::string& val, const K& name, const Var& value, bool wrap = true)
	/// Appends a member of a JSON object to val: the name as a JSON string,
	/// ": " and the value as appendJSONValue() appends it.
{
	if constexpr (std::is_same_v<K, std::string>)
		val.append(Poco::toJSON(name));
	else
		appendJSONKey(val, name);
	val.append(": ");
	appendJSONValue(val, value, wrap);
}


template <typename T>
concept NumericValue = std::is_arithmetic_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char> &&
	!std::is_same_v<T, wchar_t> && !std::is_same_v<T, char8_t> && !std::is_same_v<T, char16_t> &&
	!std::is_same_v<T, char32_t>;
	/// The arithmetic types that the generic VarHolderImpl holds as numbers: all but bool
	/// and the character types. char has its own VarHolderImpl, which holds it as a number.


template <typename T>
concept EnumValue = std::is_enum_v<T>;
	/// The enumeration types, which VarHolderImpl converts as their underlying type.


template <typename T>
concept SequenceValue = std::is_same_v<T, std::vector<typename T::value_type>> ||
	std::is_same_v<T, std::list<typename T::value_type>> || std::is_same_v<T, std::deque<typename T::value_type>>;
	/// std::vector, std::list and std::deque, which VarHolderImpl holds as arrays.


template <typename T>
concept TimeValue = std::is_same_v<T, DateTime> || std::is_same_v<T, LocalDateTime> || std::is_same_v<T, Timestamp>;
	/// The date and time values, which VarHolderImpl converts through their UTC time.


template <typename T>
[[nodiscard]] constexpr bool isIntegerType()
	/// Returns true if T is an integral type other than bool. Applied to the number types
	/// and to the underlying types of enumerations.
{
	return std::is_integral_v<T> && !std::is_same_v<T, bool>;
}


template <typename T>
[[nodiscard]] constexpr bool isSignedType()
	/// Returns true if a Var holding a T is signed: T is signed and not char,
	/// which Var converts as an unsigned byte on every platform.
{
	return std::is_signed_v<T> && !std::is_same_v<T, char>;
}


template <typename T>
[[nodiscard]] constexpr bool isNumericType()
	/// Returns true if T is an arithmetic type other than bool. Applied to the number types
	/// and to the underlying types of enumerations.
{
	return std::is_arithmetic_v<T> && !std::is_same_v<T, bool>;
}


[[noreturn]] void Foundation_API throwRangeException(Int64 value, const std::type_info& from, const std::type_info& to);
	/// Throws a RangeException saying that the given value of type from
	/// does not fit into type to. The value is formatted as appendNumber() formats it.


[[noreturn]] void Foundation_API throwRangeException(UInt64 value, const std::type_info& from, const std::type_info& to);
	/// Throws a RangeException as throwRangeException(Int64, const std::type_info&, const std::type_info&) does.


[[noreturn]] void Foundation_API throwRangeException(float value, const std::type_info& from, const std::type_info& to);
	/// Throws a RangeException as throwRangeException(Int64, const std::type_info&, const std::type_info&) does.


[[noreturn]] void Foundation_API throwRangeException(double value, const std::type_info& from, const std::type_info& to);
	/// Throws a RangeException as throwRangeException(Int64, const std::type_info&, const std::type_info&) does.


[[noreturn]] void Foundation_API throwRangeException(long double value, const std::type_info& from, const std::type_info& to);
	/// Throws a RangeException as throwRangeException(Int64, const std::type_info&, const std::type_info&) does.
	/// Where a long double is formatted through double, a value outside the range of double
	/// is not written into the message.


template <typename To, typename From>
[[noreturn]] void throwRangeException(From from)
	/// Throws a RangeException saying that from does not fit into type To.
{
	if constexpr (std::is_floating_point_v<From>)
		throwRangeException(from, typeid(From), typeid(To));
	else if constexpr (std::is_signed_v<From>)
		throwRangeException(static_cast<Int64>(from), typeid(From), typeid(To));
	else
		throwRangeException(static_cast<UInt64>(from), typeid(From), typeid(To));
}


template <typename To, typename From>
[[nodiscard]] To convertNumber(From from)
	/// Converts the arithmetic value from to To and returns it.
	///
	/// A char converts as an unsigned byte, so a char target takes the values 0 to 255.
	/// A bool converts to 0 or 1, and a number converts to bool as from != 0.
	/// An integer converts to a floating-point type only if the result is exact.
	/// A floating-point value converts to an integer type by truncation; NaN and
	/// infinity do not convert. A finite floating-point value converts to a smaller
	/// floating-point type only if it is within its range; infinity and NaN convert.
	///
	/// Throws a RangeException if the value does not fit into To.
{
	static_assert(std::is_arithmetic_v<To> && std::is_arithmetic_v<From>, "convertNumber() requires arithmetic types");

	if constexpr (std::is_same_v<From, char>)
	{
		return convertNumber<To>(static_cast<unsigned char>(from));
	}
	else if constexpr (std::is_same_v<To, char>)
	{
		return static_cast<char>(convertNumber<unsigned char>(from));
	}
	else if constexpr (std::is_same_v<To, bool>)
	{
		return from != 0;
	}
	else if constexpr (std::is_same_v<From, To> || std::is_same_v<From, bool>)
	{
		return static_cast<To>(from);
	}
	else if constexpr (std::is_integral_v<From> && std::is_integral_v<To>)
	{
		if (!std::in_range<To>(from)) throwRangeException<To>(from);
		return static_cast<To>(from);
	}
	else if constexpr (std::is_integral_v<From>)
	{
		// max() + 1 = 2^digits is exact in To; a value rounded up to it is outside the range of From,
		// so it is rejected before the conversion back.
		constexpr To UPPER = static_cast<To>(std::uintmax_t{1} << (std::numeric_limits<From>::digits - 1)) * 2;
		const To to = static_cast<To>(from);
		if (!(to < UPPER) || static_cast<From>(to) != from) throwRangeException<To>(from);
		return to;
	}
	else if constexpr (std::is_integral_v<To>)
	{
		// lowest() and 2^digits are exact in From (max() may round up); the negated comparison rejects NaN.
		constexpr From LOWER = static_cast<From>(std::numeric_limits<To>::lowest());
		constexpr From UPPER = static_cast<From>(std::uintmax_t{1} << (std::numeric_limits<To>::digits - 1)) * 2;
		const From truncated = std::trunc(from);
		if (!(truncated >= LOWER && truncated < UPPER)) throwRangeException<To>(from);
		return static_cast<To>(truncated);
	}
	else
	{
		if (std::isfinite(from) && (from < std::numeric_limits<To>::lowest() || from > std::numeric_limits<To>::max()))
			throwRangeException<To>(from);
		return static_cast<To>(from);
	}
}


[[noreturn]] void Foundation_API throwIntegerParseError(const std::string& str, bool isSigned, const std::type_info& to);
	/// Throws the exception for a string that NumberParser cannot parse as a 64-bit
	/// integer: a RangeException if str is a decimal integer outside the range of
	/// Int64 (if isSigned or for a negative number) or UInt64, otherwise a SyntaxException.
	/// The message names the type to.


[[nodiscard]] float Foundation_API parseFloat(const std::string& str);
	/// Parses str with the rules of NumberParser::parseFloat() and returns the nearest float.
	///
	/// Throws a SyntaxException if str is not a number, and a RangeException
	/// if the number is outside the range of float.


template <typename To>
[[nodiscard]] To parseNumber(const std::string& str)
	/// Parses str with NumberParser and converts the result to To with convertNumber():
	/// an integer at 64 bits of the signedness of To (a negative number for an unsigned
	/// To as Int64, so that -0 converts to 0), a floating-point number as double,
	/// for a float with parseFloat().
	///
	/// Throws a SyntaxException if str is not a number, and a RangeException
	/// if the number does not fit into To.
{
	static_assert(NumericValue<To>, "parseNumber() requires a numeric type");

	if constexpr (std::is_same_v<To, float>)
	{
		return parseFloat(str);
	}
	else if constexpr (std::is_floating_point_v<To>)
	{
		return convertNumber<To>(NumberParser::parseFloat(str));
	}
	else
	{
		std::conditional_t<std::is_signed_v<To>, Int64, UInt64> value = 0;
		bool parsed = false;
		if constexpr (std::is_signed_v<To>)
			parsed = NumberParser::tryParse64(str, value);
		else
			parsed = NumberParser::tryParseUnsigned64(str, value);
		if (parsed) return convertNumber<To>(value);

		if constexpr (!std::is_signed_v<To>)
		{
			// The unsigned parse rejects every '-'.
			Int64 negative = 0;
			if (NumberParser::tryParse64(str, negative)) return convertNumber<To>(negative);
		}
		throwIntegerParseError(str, std::is_signed_v<To>, typeid(To));
	}
}


void Foundation_API timeFromEpochMicroseconds(Int64 microseconds, DateTime& dateTime);
	/// Sets dateTime to the given number of microseconds since the epoch.
	///
	/// Throws a RangeException outside the years 0 to 9999, which DateTime supports.


void Foundation_API timeFromEpochMicroseconds(Int64 microseconds, LocalDateTime& localDateTime);
	/// Sets localDateTime to the given number of microseconds since the epoch.
	///
	/// Throws a RangeException if the time or the local time is outside the
	/// years 0 to 9999, which DateTime supports.


void Foundation_API timeFromEpochMicroseconds(Int64 microseconds, Timestamp& timestamp);
	/// Sets timestamp to the given number of microseconds since the epoch.


void Foundation_API appendNumber(std::string& str, Int64 value);
	/// Appends value in decimal notation to str.


void Foundation_API appendNumber(std::string& str, UInt64 value);
	/// Appends value in decimal notation to str.


void Foundation_API appendNumber(std::string& str, float value);
	/// Appends value to str as NumberFormatter::append() formats a float.


void Foundation_API appendNumber(std::string& str, double value);
	/// Appends value to str as NumberFormatter::append() formats a double.


void Foundation_API appendNumber(std::string& str, long double value);
	/// Appends value to str as Var::toString(const Var&) describes it.


void Foundation_API appendJSONNumber(std::string& json, Int64 value);
	/// Appends value in JSON format to json, as appendNumber() appends it.


void Foundation_API appendJSONNumber(std::string& json, UInt64 value);
	/// Appends value in JSON format to json, as appendNumber() appends it.


void Foundation_API appendJSONNumber(std::string& json, float value);
	/// Appends value in JSON format to json: as appendNumber(), but NaN and
	/// infinity as null and a negative zero as 0.


void Foundation_API appendJSONNumber(std::string& json, double value);
	/// Appends value in JSON format to json: as appendNumber(), but NaN and
	/// infinity as null and a negative zero as 0.


void Foundation_API appendJSONNumber(std::string& json, long double value);
	/// Appends value in JSON format to json: as appendNumber(), but NaN and
	/// infinity as null and a negative zero as 0.


struct ElementCursor
	/// The position of an iterator over the elements of a Var (see VarHolder::moveCursor()).
	/// For a container without access by position in constant time, it also keeps
	/// the container's iterator, so that stepping through the container takes constant time.
{
	enum class State: unsigned char
	{
		UNSET,    /// VarHolder::moveCursor() has not been called yet.
		POSITION, /// The position is enough to access the element.
		ITERATOR  /// iterator holds the container's const_iterator at position.
	};

	static constexpr std::size_t ITERATOR_SIZE = 2 * sizeof(void*);
		/// The size of the largest container iterator that the cursor keeps.

	State state = State::UNSET;
	std::size_t position = 0;
	std::array<std::byte, ITERATOR_SIZE> iterator{};
};


template <typename It>
[[nodiscard]] constexpr bool keepsIterator()
	/// Returns true if an ElementCursor keeps a container iterator of type It: an
	/// iterator without random access that fits into the cursor and can be copied
	/// as bytes (debug iterators of some standard libraries cannot).
{
	return !std::is_base_of_v<std::random_access_iterator_tag, typename std::iterator_traits<It>::iterator_category> &&
		std::is_trivially_copyable_v<It> && sizeof(It) <= ElementCursor::ITERATOR_SIZE;
}


template <typename C>
void moveCursor(const C& container, ElementCursor& cursor, std::size_t position)
	/// Moves the cursor of an iterator over container to position, which is at most
	/// the size of the container. Implements VarHolder::moveCursor() for a container.
{
	using ConstIterator = decltype(container.begin());
	if constexpr (keepsIterator<ConstIterator>())
	{
		ConstIterator it;
		if (cursor.state == ElementCursor::State::ITERATOR)
		{
			std::memcpy(&it, cursor.iterator.data(), sizeof(it));
			std::advance(it, static_cast<std::ptrdiff_t>(position) - static_cast<std::ptrdiff_t>(cursor.position));
		}
		else if (position <= container.size() / 2)
		{
			it = std::next(container.begin(), static_cast<std::ptrdiff_t>(position));
		}
		else
		{
			it = std::prev(container.end(), static_cast<std::ptrdiff_t>(container.size() - position));
		}
		std::memcpy(cursor.iterator.data(), &it, sizeof(it));
		cursor.state = ElementCursor::State::ITERATOR;
	}
	else
	{
		cursor.state = ElementCursor::State::POSITION;
	}
	cursor.position = position;
}


template <typename C>
[[nodiscard]] auto cursorIterator(const C& container, const ElementCursor& cursor, std::size_t position)
	/// Returns the iterator to the element of container at position, which is less
	/// than the size of the container. Uses the iterator that the cursor keeps
	/// if it is at position.
{
	using ConstIterator = decltype(container.begin());
	if constexpr (keepsIterator<ConstIterator>())
	{
		if (cursor.state == ElementCursor::State::ITERATOR && cursor.position == position)
		{
			ConstIterator it;
			std::memcpy(&it, cursor.iterator.data(), sizeof(it));
			return it;
		}
	}
	return std::next(container.begin(), static_cast<std::ptrdiff_t>(position));
}


template <typename S>
void assignSequence(S& target, const S& source)
	/// Replaces the elements of target with copies of the elements of source.
	/// A vector keeps its capacity. Requires that source is not part of target.
	/// If copying an element throws, target holds the elements copied so far.
{
	target.clear();
	target.insert(target.end(), source.begin(), source.end());
}


} // namespace Impl


class Foundation_API VarHolder
	/// Interface for a data holder used by the Var class.
	/// Provides methods to convert between data types.
	///
	/// POCO provides the holders, specializations of VarHolderImpl, for the C++
	/// arithmetic types, std::string, UTF16String, DateTime, LocalDateTime, Timestamp,
	/// UUID, the sequences of Var, Struct and Pair; the JSON and Data libraries
	/// provide the holders of their value types. A holder written outside POCO,
	/// usually a specialization VarHolderImpl<V> for a value type V, follows this contract:
	///   - It implements type(), which returns typeid(V), clone(), which creates a copy
	///     in the given Placeholder, which is empty (see cloneHolder()), and
	///     "const V& value() const", which Var::extract() returns.
	///   - A holder derived from another holder overrides clone(), otherwise a copy
	///     of the Var is a holder of the base class, and moveTo(), otherwise it is
	///     stored on the heap.
	///   - moveTo() moves the value into the given Placeholder, which is empty
	///     (see moveHolder()), and is noexcept if moving the value cannot throw.
	///   - A holder is stored in the local buffer of the Placeholder if it fits and
	///     either declares moveTo() itself as noexcept, or keeps the default moveTo()
	///     and its constructor from the value is noexcept; a private or overloaded
	///     moveTo() puts it on the heap. "using ConstructsOnlyValue = VarHolderImpl;"
	///     states that the constructors do nothing but construct the value, instead
	///     of noexcept constructors; "using DestroysOnlyValue = VarHolderImpl;" states
	///     that the destructor does nothing but destroy the value, so that Var reuses
	///     the storage of a trivially destructible value without calling it, and
	///     treats a holder of a trivially copyable value or a string as holding no Var.
	///   - A holder of a container of Var overrides size(), at() and element(), and
	///     moveCursor() if element() takes linear time.
	///   - The protected functions moveTo(), assignFrom(), holdsAddress(),
	///     assignContainerFrom(), assignNumber(), cloneUnderlying(), at(), moveCursor()
	///     and element() are called only by Var and its iterators; a holder may override them.
	///   - Type ids (Impl::VAR_TYPE_ID) are internal to POCO and fixed: Var recognizes
	///     every other holder, also one derived from a POCO holder, by type().
	///
	/// The convert() functions of this class throw BadCastException, except the
	/// conversion to Poco::UTF16String, which converts the conversion to std::string;
	/// a holder overrides those of the conversions it supports.
{
public:
	template <typename T, typename V>
	[[nodiscard]] static constexpr unsigned char holderTypeId() noexcept
		/// Returns the type id of the holder T for a value of type V (see
		/// Placeholder::holderTypeId()): Impl::VAR_TYPE_ID<V> if T is
		/// VarHolderImpl<V>, otherwise Poco::Impl::TYPE_ID_OTHER.
	{
		if constexpr (std::is_same_v<T, VarHolderImpl<V>> && Impl::VAR_TYPE_ID<V> != Poco::Impl::TYPE_ID_OTHER)
		{
			static_assert(std::is_same_v<typename Impl::VarTypeOfId<Impl::VAR_TYPE_ID<V>>::Type, V>,
				"a type id belongs to one value type, and only POCO assigns type ids (see POCO_VAR_TYPE_ID)");
			return Impl::VAR_TYPE_ID<V>;
		}
		else return Poco::Impl::TYPE_ID_OTHER;
	}

	virtual ~VarHolder() = default;
		/// Destroys the VarHolder.

	[[nodiscard]] virtual VarHolder* clone(Placeholder<VarHolder>* pHolder) const = 0;
		/// Implementation must implement this function to
		/// deep-copy the VarHolder.
		/// If small object optimization is enabled (i.e. if
		/// POCO_NO_SOO is not defined), VarHolder will be
		/// instantiated in-place if the Placeholder can
		/// store it in its local buffer (see Placeholder).
		/// The Placeholder must be empty.

	[[nodiscard]] virtual const std::type_info& type() const = 0;
		/// Implementation must return the type information
		/// (typeid) for the stored content.

	virtual void convert(Int8& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Int16& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Int32& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Int64& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt8& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt16& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt32& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UInt64& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(DateTime& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(LocalDateTime& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Timestamp& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(UUID& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

#ifndef POCO_INT64_IS_LONG

	void convert(long& val) const;
		/// Calls convert(Int64) or convert(Int32), whichever has the width of long.

	void convert(unsigned long& val) const;
		/// Calls convert(UInt64) or convert(UInt32), whichever has the width of unsigned long.

#else

	virtual void convert(long long& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(unsigned long long & val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

#endif

	virtual void convert(bool& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(float& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(double& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(char& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(std::string& val) const;
		/// Throws BadCastException. Must be overridden in a type
		/// specialization in order to support the conversion.

	virtual void convert(Poco::UTF16String& val) const;
		/// Converts the conversion to std::string to UTF-16 and assigns it to val.
		/// Throws BadCastException if the value has no conversion to std::string.

	virtual void appendJSON(std::string& json) const;
		/// Appends the value in JSON format to json (see Var::toString(const Var&)).
		///
		/// The default implementation appends the conversion to std::string.
		/// A specialization whose value is a JSON string, number, array or
		/// object overrides it.

	[[nodiscard]] virtual bool isArray() const;
		/// Returns false. Must be overridden by a type
		/// specialization that holds an array.

	[[nodiscard]] virtual bool isVector() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isList() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isDeque() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isStruct() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isOrdered() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isInteger() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isSigned() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isNumeric() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isBoolean() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isString() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isDate() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isTime() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isDateTime() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual bool isUUID() const;
		/// Returns false. Must be properly overridden in a type
		/// specialization in order to support the diagnostic.

	[[nodiscard]] virtual std::size_t size() const;
		/// Returns 1 iff Var is not empty or this function overridden.

protected:
	VarHolder() = default;
		/// Creates the VarHolder.

	// GCC 12 rejects a dependent noexcept on an override unless the base states noexcept(false).
	virtual VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(false);
		/// Moves the held value into a new VarHolder in pVarHolder,
		/// which must be empty, and returns it. The value of this VarHolder is valid but
		/// unspecified afterwards. The default implementation copies the value with clone().

	[[nodiscard]] virtual bool assignFrom(const VarHolder& source);
		/// Replaces the held value with a copy of the value of source and
		/// returns true, if this VarHolder can do so in place and the
		/// assignment has no effect if it throws. Returns false without a
		/// change otherwise. The default implementation returns false.
		/// Requires that source holds the same value type as this VarHolder.

	[[nodiscard]] virtual bool holdsAddress(const void* pAddress) const;
		/// Returns true if pAddress is the address of the value held, of one
		/// of its Var elements, or of anything those elements hold. The default
		/// implementation returns true, so that a holder that does not know its
		/// elements is treated as possibly containing any address.

	[[nodiscard]] virtual bool assignContainerFrom(const VarHolder& source);
		/// Replaces the held value with a copy of the value of source in place,
		/// reusing the nodes of a Struct backed by std::map or the buffer of a vector, and returns
		/// true, if this VarHolder supports it. Returns false without a change
		/// otherwise; the default implementation returns false.
		/// Requires that source holds the same value type as this VarHolder and that
		/// neither value is part of the other (see holdsAddress()). If copying an
		/// element throws, the held value is valid but may be partly assigned.

	virtual bool assignNumber(const VarHolder& number);
		/// Replaces the held number with the number held by number, converted
		/// to the type held as convert() converts it, and returns true. Returns
		/// false without a change if this VarHolder holds no number or cannot
		/// convert to its type. The default implementation returns false.
		/// Requires that number holds an Int64, a UInt64, a double or a long double.
		///
		/// Throws a RangeException if the number does not fit; the held
		/// number is unchanged then.

	virtual VarHolder* cloneUnderlying(Placeholder<VarHolder>* pVarHolder) const;
		/// For an unscoped enumeration, stores a VarHolder of the value as its
		/// underlying integer type in pVarHolder and returns it; the arithmetic
		/// operators of Var compute with that integer. Returns nullptr
		/// for other values. The default implementation returns nullptr.
		///
		/// Throws an InvalidArgumentException for a scoped enumeration, which
		/// has no arithmetic.

	[[nodiscard]] virtual Var& at(std::size_t index);
		/// Returns the element at index of an array, or the member with the key
		/// index of a struct with integer keys, which is inserted if it is missing.
		///
		/// Throws InvalidAccessException if the value is not such a container,
		/// RangeException if index is out of the range of an array.

	[[nodiscard]] virtual const Var& at(std::size_t index) const;
		/// Returns the element at index of an array, or the member with the key
		/// index of a struct with integer keys.
		///
		/// Throws InvalidAccessException if the value is not such a container,
		/// RangeException if index is out of the range of an array,
		/// NotFoundException if the struct has no such member.

	[[nodiscard]] virtual Var& at(std::string_view name);
		/// Returns the member with the given name of a struct with string keys,
		/// which is inserted if it is missing.
		///
		/// Throws InvalidAccessException if the value is not such a struct.

	[[nodiscard]] virtual const Var& at(std::string_view name) const;
		/// Returns the member with the given name of a struct with string keys.
		///
		/// Throws InvalidAccessException if the value is not such a struct,
		/// NotFoundException if the struct has no such member.

	virtual void moveCursor(Impl::ElementCursor& cursor, std::size_t position) const;
		/// Moves the cursor of an iterator over the elements (see element()) to
		/// position, which is at most size(). The default implementation sets the
		/// position; a container whose element() takes linear time keeps its
		/// iterator in the cursor (see Impl::moveCursor()).

	[[nodiscard]] virtual const Var* element(const Impl::ElementCursor& cursor, std::size_t position) const;
		/// Returns the element at position in the iteration order: the elements of
		/// an array, the member values of a struct in the order of its iterator.
		/// Uses the cursor if moveCursor() has moved it to position.
		///
		/// Returns nullptr if position is not less than size() or the value is not
		/// a container. The default implementation returns nullptr.
		///
		/// Throws InvalidAccessException for a container whose elements are not Var.

	[[nodiscard]] virtual Var* element(const Impl::ElementCursor& cursor, std::size_t position);
		/// Returns the element at position like the const overload, for writing.
		///
		/// The default implementation returns the element of the const overload.
		/// A container that must know about changes of its elements, for example
		/// to rebuild a cached conversion, overrides it.

	void appendStringAsJSON(std::string& json) const;
		/// Appends the conversion to std::string as a JSON string to json.

	template <typename T>
	[[nodiscard]] VarHolder* cloneHolder(Placeholder<VarHolder>* pVarHolder, const T& val) const
		/// Instantiates value holder wrapper.
		///
		/// Called from clone() member function of the implementation.
		///
		/// When the small object optimization is enabled (POCO_NO_SOO not
		/// defined), if the Placeholder cannot store the wrapper in
		/// its local buffer (see Placeholder), holder is instantiated on
		/// the heap, otherwise it is instantiated in-place (in the
		/// pre-allocated buffer inside the holder).
	{
		poco_check_ptr (pVarHolder);
		return pVarHolder->create<VarHolderImpl<T>, T>(val);
	}

	template <typename T>
	[[nodiscard]] VarHolder* moveHolder(Placeholder<VarHolder>* pVarHolder, T& val)
		/// Instantiates value holder wrapper from val, which is moved.
		///
		/// Called from moveTo() member function of the implementation.
	{
		poco_assert_dbg (pVarHolder != nullptr);
		return pVarHolder->create<VarHolderImpl<T>, T>(std::move(val));
	}

	[[nodiscard]] static bool varHoldsAddress(const Var& var, const void* pAddress);
		/// Returns true if pAddress is the address of var or of anything it holds
		/// (see holdsAddress()).

	template <typename C>
	[[nodiscard]] static bool containerHoldsAddress(const C& container, const void* pAddress);
		/// Returns true if an element of container, a Struct or a sequence of Var,
		/// holds pAddress (see varHoldsAddress()).

	template <typename S>
	[[nodiscard]] bool sequenceHoldsAddress(const S& sequence, const void* pAddress) const
		/// Implements holdsAddress() for a holder of sequence, a std::vector,
		/// std::list or std::deque, which knows its elements only if they are Var.
	{
		if constexpr (std::is_same_v<typename S::value_type, Var>)
			return &sequence == pAddress || containerHoldsAddress(sequence, pAddress);
		else
			return VarHolder::holdsAddress(pAddress);
	}

	template <typename S>
	[[nodiscard]] bool assignSequenceFrom(S& sequence, const VarHolder& source)
		/// Implements assignContainerFrom() for a holder of sequence, a std::vector,
		/// std::list or std::deque, which is assigned in place only if its elements are Var.
	{
		if constexpr (std::is_same_v<typename S::value_type, Var>)
		{
			poco_assert_dbg (source.type() == type());
			Impl::assignSequence(sequence, static_cast<const VarHolderImpl<S>&>(source).value());
			return true;
		}
		else
			return VarHolder::assignContainerFrom(source);
	}

private:
	friend class Var;
	friend class Impl::VarPosition;
	friend union Placeholder<VarHolder>;
};


//
// inlines
//


inline VarHolder* VarHolder::moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(false)
{
	return clone(pVarHolder);
}


inline bool VarHolder::assignFrom(const VarHolder& /*source*/)
{
	return false;
}


inline bool VarHolder::holdsAddress(const void* /*pAddress*/) const
{
	return true;
}


inline bool VarHolder::assignContainerFrom(const VarHolder& /*source*/)
{
	return false;
}


inline bool VarHolder::assignNumber(const VarHolder& /*number*/)
{
	return false;
}


inline VarHolder* VarHolder::cloneUnderlying(Placeholder<VarHolder>* /*pVarHolder*/) const
{
	return nullptr;
}


#ifndef POCO_INT64_IS_LONG


inline void VarHolder::convert(long& val) const
{
	std::conditional_t<sizeof(long) == sizeof(Int64), Int64, Int32> tmp = 0;
	convert(tmp);
	val = static_cast<long>(tmp);
}


inline void VarHolder::convert(unsigned long& val) const
{
	std::conditional_t<sizeof(unsigned long) == sizeof(UInt64), UInt64, UInt32> tmp = 0;
	convert(tmp);
	val = static_cast<unsigned long>(tmp);
}


#endif


inline void VarHolder::moveCursor(Impl::ElementCursor& cursor, std::size_t position) const
{
	cursor.state = Impl::ElementCursor::State::POSITION;
	cursor.position = position;
}


inline const Var* VarHolder::element(const Impl::ElementCursor& /*cursor*/, std::size_t /*position*/) const
{
	return nullptr;
}


inline Var* VarHolder::element(const Impl::ElementCursor& cursor, std::size_t position)
{
	return const_cast<Var*>(std::as_const(*this).element(cursor, position));
}


template <typename T>
class VarHolderImpl: public VarHolder
	/// Template based implementation of a VarHolder.
	/// This class provides type storage for user-defined types
	/// that do not have VarHolderImpl specialization.
	///
	/// The actual conversion work happens in the template specializations
	/// of this class.
	///
	/// VarHolderImpl throws following exceptions:
	///		BadCastException (if the requested conversion is not implemented)
	///		RangeException (if an attempt is made to assign a numeric value outside of the target min/max limits
	///		SyntaxException (if an attempt is made to convert a string containing non-numeric characters to number)
	///
	/// In order to support efficient direct extraction of the held value,
	/// all specializations must additionally implement a public member function:
	///
	///     const T& value() const
	///
	/// returning a const reference to the actual stored value.
{
public:
	explicit VarHolderImpl(const T& val) noexcept(std::is_nothrow_copy_constructible_v<T>): _val(val)
	{
	}

	explicit VarHolderImpl(T&& val) noexcept(std::is_nothrow_move_constructible_v<T>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(T);
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const T& value() const
	{
		return _val;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<T> || std::is_nothrow_copy_constructible_v<T>) override
	{
		// A throwing move is used only if the copy can throw as well;
		// such a holder is stored on the heap, where moveTo() is not called.
		if constexpr (std::is_nothrow_move_constructible_v<T> ||
			(std::is_move_constructible_v<T> && !std::is_nothrow_copy_constructible_v<T>))
			return moveHolder(pVarHolder, _val);
		else
			return clone(pVarHolder);
	}

private:
	T _val;
};


namespace Impl {


template <typename T>
concept ConversionTarget = requires (const VarHolder& holder, T& value) { holder.convert(value); };
	/// A type to which VarHolder::convert() converts.


} // namespace Impl


template <Impl::NumericValue T>
class VarHolderImpl<T>: public VarHolder
	/// The VarHolder for the arithmetic types other than bool and the character types.
	/// It converts to the other arithmetic types with Impl::convertNumber().
	/// An integer also converts to the time values as microseconds since the epoch.
{
public:
	static_assert(std::is_floating_point_v<T> || sizeof(T) <= sizeof(Int64),
		"VarHolderImpl holds integers of at most 64 bits, which it formats as Int64 or UInt64");

	explicit VarHolderImpl(T val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(T);
	}

	void convert(Int8& val) const override
	{
		val = Impl::convertNumber<Int8>(_val);
	}

	void convert(Int16& val) const override
	{
		val = Impl::convertNumber<Int16>(_val);
	}

	void convert(Int32& val) const override
	{
		val = Impl::convertNumber<Int32>(_val);
	}

	void convert(Int64& val) const override
	{
		val = Impl::convertNumber<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		val = Impl::convertNumber<UInt8>(_val);
	}

	void convert(UInt16& val) const override
	{
		val = Impl::convertNumber<UInt16>(_val);
	}

	void convert(UInt32& val) const override
	{
		val = Impl::convertNumber<UInt32>(_val);
	}

	void convert(UInt64& val) const override
	{
		val = Impl::convertNumber<UInt64>(_val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = Impl::convertNumber<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = Impl::convertNumber<unsigned long long>(_val);
	}

#endif

	void convert(bool& val) const override
	{
		val = Impl::convertNumber<bool>(_val);
	}

	void convert(float& val) const override
	{
		val = Impl::convertNumber<float>(_val);
	}

	void convert(double& val) const override
	{
		val = Impl::convertNumber<double>(_val);
	}

	void convert(char& val) const override
	{
		val = Impl::convertNumber<char>(_val);
	}

	void convert(std::string& val) const override
	{
		val.clear();
		Impl::appendNumber(val, static_cast<FormattedType>(_val));
	}

	void appendJSON(std::string& json) const override
	{
		Impl::appendJSONNumber(json, static_cast<FormattedType>(_val));
	}

	void convert(DateTime& val) const override
	{
		if constexpr (HOLDS_EPOCH_MICROSECONDS)
			Impl::timeFromEpochMicroseconds(Impl::convertNumber<Int64>(_val), val);
		else
			VarHolder::convert(val);
	}

	void convert(LocalDateTime& val) const override
	{
		if constexpr (HOLDS_EPOCH_MICROSECONDS)
			Impl::timeFromEpochMicroseconds(Impl::convertNumber<Int64>(_val), val);
		else
			VarHolder::convert(val);
	}

	void convert(Timestamp& val) const override
	{
		if constexpr (HOLDS_EPOCH_MICROSECONDS)
			Impl::timeFromEpochMicroseconds(Impl::convertNumber<Int64>(_val), val);
		else
			VarHolder::convert(val);
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const T& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isInteger() const override
	{
		return Impl::isIntegerType<T>();
	}

	[[nodiscard]] bool isSigned() const override
	{
		return Impl::isSignedType<T>();
	}

	[[nodiscard]] bool isNumeric() const override
	{
		return Impl::isNumericType<T>();
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	bool assignNumber(const VarHolder& number) override
	{
		// There is no convert(long double&); arithmetic with a long double gives a long double anyway.
		if constexpr (Impl::ConversionTarget<T>)
		{
			T value = 0;
			number.convert(value);
			_val = value;
			return true;
		}
		else
		{
			return false;
		}
	}

private:
	static constexpr bool HOLDS_EPOCH_MICROSECONDS = std::is_integral_v<T>;

	using FormattedType = std::conditional_t<std::is_floating_point_v<T>, T,
		std::conditional_t<std::is_signed_v<T>, Int64, UInt64>>;
		/// The type of the Impl::appendNumber() overload that formats the value.

	T _val;
};


template <Impl::EnumValue T>
class VarHolderImpl<T>: public VarHolder
	/// The VarHolder for enumeration types. It converts the value as its
	/// underlying type, with Impl::convertNumber().
{
public:
	explicit VarHolderImpl(T val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	const std::type_info& type() const override
	{
		return typeid(T);
	}

	void convert(Int8& val) const override
	{
		val = Impl::convertNumber<Int8>(underlyingValue());
	}

	void convert(Int16& val) const override
	{
		val = Impl::convertNumber<Int16>(underlyingValue());
	}

	void convert(Int32& val) const override
	{
		val = Impl::convertNumber<Int32>(underlyingValue());
	}

	void convert(Int64& val) const override
	{
		val = Impl::convertNumber<Int64>(underlyingValue());
	}

	void convert(UInt8& val) const override
	{
		val = Impl::convertNumber<UInt8>(underlyingValue());
	}

	void convert(UInt16& val) const override
	{
		val = Impl::convertNumber<UInt16>(underlyingValue());
	}

	void convert(UInt32& val) const override
	{
		val = Impl::convertNumber<UInt32>(underlyingValue());
	}

	void convert(UInt64& val) const override
	{
		val = Impl::convertNumber<UInt64>(underlyingValue());
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = Impl::convertNumber<long long>(underlyingValue());
	}

	void convert(unsigned long long& val) const override
	{
		val = Impl::convertNumber<unsigned long long>(underlyingValue());
	}

#endif

	void convert(bool& val) const override
	{
		val = Impl::convertNumber<bool>(underlyingValue());
	}

	void convert(float& val) const override
	{
		val = Impl::convertNumber<float>(underlyingValue());
	}

	void convert(double& val) const override
	{
		val = Impl::convertNumber<double>(underlyingValue());
	}

	void convert(char& val) const override
	{
		val = Impl::convertNumber<char>(underlyingValue());
	}

	void convert(std::string& val) const override
	{
		val.clear();
		Impl::appendNumber(val, Impl::convertNumber<FormattedType>(underlyingValue()));
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const T& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isInteger() const override
	{
		return Impl::isIntegerType<std::underlying_type_t<T>>();
	}

	[[nodiscard]] bool isSigned() const override
	{
		return Impl::isSignedType<std::underlying_type_t<T>>();
	}

	[[nodiscard]] bool isNumeric() const override
	{
		return Impl::isNumericType<std::underlying_type_t<T>>();
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	VarHolder* cloneUnderlying(Placeholder<VarHolder>* pVarHolder) const override
	{
		if constexpr (std::is_convertible_v<T, std::underlying_type_t<T>>)
			return cloneHolder(pVarHolder, static_cast<IntegerType>(underlyingValue()));
		else
			throw InvalidArgumentException("Arithmetic is not defined for a scoped enumeration");
	}

private:
	using FormattedType = std::conditional_t<Impl::isSignedType<std::underlying_type_t<T>>(), Int64, UInt64>;
		/// The type in which the value is formatted as its number; an underlying char
		/// is an unsigned byte, as in convertNumber().

	using IntegerType = std::conditional_t<std::is_same_v<std::underlying_type_t<T>, char>, unsigned char, std::underlying_type_t<T>>;
		/// The integer type of arithmetic with an unscoped enumeration; an underlying
		/// char is an unsigned byte, as in convertNumber().

	[[nodiscard]] std::underlying_type_t<T> underlyingValue() const
	{
		return static_cast<std::underlying_type_t<T>>(_val);
	}

	T _val;
};


template <>
class Foundation_API VarHolderImpl<bool>: public VarHolder
{
public:
	explicit VarHolderImpl(bool val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.
	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(Int8& val) const override
	{
		val = Impl::convertNumber<Int8>(_val);
	}

	void convert(Int16& val) const override
	{
		val = Impl::convertNumber<Int16>(_val);
	}

	void convert(Int32& val) const override
	{
		val = Impl::convertNumber<Int32>(_val);
	}

	void convert(Int64& val) const override
	{
		val = Impl::convertNumber<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		val = Impl::convertNumber<UInt8>(_val);
	}

	void convert(UInt16& val) const override
	{
		val = Impl::convertNumber<UInt16>(_val);
	}

	void convert(UInt32& val) const override
	{
		val = Impl::convertNumber<UInt32>(_val);
	}

	void convert(UInt64& val) const override
	{
		val = Impl::convertNumber<UInt64>(_val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = Impl::convertNumber<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = Impl::convertNumber<unsigned long long>(_val);
	}

#endif

	void convert(bool& val) const override
	{
		val = _val;
	}

	void convert(float& val) const override
	{
		val = Impl::convertNumber<float>(_val);
	}

	void convert(double& val) const override
	{
		val = Impl::convertNumber<double>(_val);
	}

	void convert(char& val) const override
	{
		val = Impl::convertNumber<char>(_val);
	}

	void convert(std::string& val) const override;

	void appendJSON(std::string& json) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const bool& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isBoolean() const override
	{
		return true;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	bool _val;
};


template <>
class Foundation_API VarHolderImpl<char>: public VarHolder
{
public:
	explicit VarHolderImpl(char val) noexcept: _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(Int8& val) const override
	{
		val = Impl::convertNumber<Int8>(_val);
	}

	void convert(Int16& val) const override
	{
		val = Impl::convertNumber<Int16>(_val);
	}

	void convert(Int32& val) const override
	{
		val = Impl::convertNumber<Int32>(_val);
	}

	void convert(Int64& val) const override
	{
		val = Impl::convertNumber<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		val = Impl::convertNumber<UInt8>(_val);
	}

	void convert(UInt16& val) const override
	{
		val = Impl::convertNumber<UInt16>(_val);
	}

	void convert(UInt32& val) const override
	{
		val = Impl::convertNumber<UInt32>(_val);
	}

	void convert(UInt64& val) const override
	{
		val = Impl::convertNumber<UInt64>(_val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = Impl::convertNumber<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = Impl::convertNumber<unsigned long long>(_val);
	}

#endif

	void convert(bool& val) const override
	{
		val = Impl::convertNumber<bool>(_val);
	}

	void convert(float& val) const override
	{
		val = Impl::convertNumber<float>(_val);
	}

	void convert(double& val) const override
	{
		val = Impl::convertNumber<double>(_val);
	}

	void convert(char& val) const override
	{
		val = _val;
	}

	void convert(std::string& val) const override;

	void appendJSON(std::string& json) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const char& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isInteger() const override
	{
		return Impl::isIntegerType<char>();
	}

	[[nodiscard]] bool isSigned() const override
	{
		return Impl::isSignedType<char>();
	}

	[[nodiscard]] bool isNumeric() const override
	{
		return Impl::isNumericType<char>();
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	bool assignNumber(const VarHolder& number) override
	{
		char value = 0;
		number.convert(value);
		_val = value;
		return true;
	}

private:
	char _val;
};


template <>
class Foundation_API VarHolderImpl<std::string>: public VarHolder
{
public:
	explicit VarHolderImpl(const char* pVal): _val(pVal)
	{
	}

	explicit VarHolderImpl(const std::string& val) : _val(val)
	{
	}

	explicit VarHolderImpl(std::string&& val) noexcept: _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(Int8& val) const override
	{
		val = Impl::parseNumber<Int8>(_val);
	}

	void convert(Int16& val) const override
	{
		val = Impl::parseNumber<Int16>(_val);
	}

	void convert(Int32& val) const override
	{
		val = Impl::parseNumber<Int32>(_val);
	}

	void convert(Int64& val) const override
	{
		val = Impl::parseNumber<Int64>(_val);
	}

	void convert(UInt8& val) const override
	{
		val = Impl::parseNumber<UInt8>(_val);
	}

	void convert(UInt16& val) const override
	{
		val = Impl::parseNumber<UInt16>(_val);
	}

	void convert(UInt32& val) const override
	{
		val = Impl::parseNumber<UInt32>(_val);
	}

	void convert(UInt64& val) const override
	{
		val = Impl::parseNumber<UInt64>(_val);
	}

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override
	{
		val = Impl::parseNumber<long long>(_val);
	}

	void convert(unsigned long long& val) const override
	{
		val = Impl::parseNumber<unsigned long long>(_val);
	}

#endif

	void convert(bool& val) const override;

	void convert(float& val) const override
	{
		val = Impl::parseNumber<float>(_val);
	}

	void convert(double& val) const override
	{
		val = Impl::parseNumber<double>(_val);
	}

	void convert(char& val) const override;

	void convert(std::string& val) const override
	{
		val = _val;
	}

	void convert(Poco::UTF16String& val) const override;

	void appendJSON(std::string& json) const override;

	void convert(DateTime& val) const override;

	void convert(LocalDateTime& ldt) const override;

	void convert(Timestamp& ts) const override;

	void convert(UUID& uuid) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const std::string& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isString() const override
	{
		return true;
	}

	[[nodiscard]] std::size_t size() const override
	{
		return _val.length();
	}

	char& operator[](std::string::size_type n)
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

	const char& operator[](std::string::size_type n) const
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool assignFrom(const VarHolder& source) override
	{
		// A member function of basic_string that throws has no effect on the string.
		poco_assert_dbg (source.type() == type());
		_val = static_cast<const VarHolderImpl&>(source)._val;
		return true;
	}

private:
	std::string _val;
};


template <>
class Foundation_API VarHolderImpl<UTF16String>: public VarHolder
{
public:
	explicit VarHolderImpl(const char* pVal);

	explicit VarHolderImpl(const Poco::UTF16String& val) : _val(val)
	{
	}

	explicit VarHolderImpl(Poco::UTF16String&& val) noexcept: _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(Int8& val) const override;

	void convert(Int16& val) const override;

	void convert(Int32& val) const override;

	void convert(Int64& val) const override;

	void convert(UInt8& val) const override;

	void convert(UInt16& val) const override;

	void convert(UInt32& val) const override;

	void convert(UInt64& val) const override;

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override;

	void convert(unsigned long long& val) const override;

#endif

	void convert(bool& val) const override;

	void convert(float& val) const override;

	void convert(double& val) const override;

	void convert(char& val) const override;

	void convert(Poco::UTF16String& val) const override
	{
		val = _val;
	}

	void convert(std::string& val) const override;

	void appendJSON(std::string& json) const override;

	void convert(DateTime& val) const override;

	void convert(LocalDateTime& ldt) const override;

	void convert(Timestamp& ts) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const Poco::UTF16String& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isString() const override
	{
		return true;
	}

	[[nodiscard]] std::size_t size() const override
	{
		return _val.length();
	}

	UTF16Char& operator[](Poco::UTF16String::size_type n)
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

	const UTF16Char& operator[](Poco::UTF16String::size_type n) const
	{
		if (n < size()) return _val.operator[](n);

		throw RangeException("String index out of range");
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool assignFrom(const VarHolder& source) override
	{
		// A member function of basic_string that throws has no effect on the string.
		poco_assert_dbg (source.type() == type());
		_val = static_cast<const VarHolderImpl&>(source)._val;
		return true;
	}

private:
	[[nodiscard]] std::string toStdString() const;

	Poco::UTF16String _val;
};


// Matched by its template arguments, not by a constrained VarHolderImpl<C>: GCC 12 gives internal linkage
// to the members of a partial specialization whose arguments repeat those of another one (the number
// holder), so Foundation could not export their explicit instantiations.
template <template <typename, typename> class S, typename E, typename A>
	requires Impl::SequenceValue<S<E, A>>
class VarHolderImpl<S<E, A>>: public VarHolder
	/// The VarHolder for std::vector, std::list and std::deque. Var accesses
	/// and iterates over their elements if they are Var.
{
public:
	explicit VarHolderImpl(const S<E, A>& val): _val(val)
	{
	}

	explicit VarHolderImpl(S<E, A>&& val) noexcept(std::is_nothrow_move_constructible_v<S<E, A>>): _val(std::move(val))
	{
	}

	~VarHolderImpl() override = default;

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	[[nodiscard]] const std::type_info& type() const override
	{
		return typeid(S<E, A>);
	}

	void convert(std::string& val) const override
	{
		std::string json;
		Impl::containerToJSON(_val, json);
		val = std::move(json);
	}

	void appendJSON(std::string& json) const override
	{
		Impl::containerToJSON(_val, json);
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const S<E, A>& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isArray() const override
	{
		return true;
	}

	[[nodiscard]] bool isVector() const override
	{
		return IS_VECTOR;
	}

	[[nodiscard]] bool isList() const override
	{
		return IS_LIST;
	}

	[[nodiscard]] bool isDeque() const override
	{
		return IS_DEQUE;
	}

	[[nodiscard]] std::size_t size() const override
	{
		return _val.size();
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept(std::is_nothrow_move_constructible_v<S<E, A>>) override
	{
		return moveHolder(pVarHolder, _val);
	}

	[[nodiscard]] bool holdsAddress(const void* pAddress) const override
	{
		return sequenceHoldsAddress(_val, pAddress);
	}

	[[nodiscard]] bool assignContainerFrom(const VarHolder& source) override
	{
		return assignSequenceFrom(_val, source);
	}

	using VarHolder::at;

	[[nodiscard]] Var& at(std::size_t index) override
	{
		return const_cast<Var&>(std::as_const(*this).at(index));
	}

	[[nodiscard]] const Var& at(std::size_t index) const override
	{
		if constexpr (std::is_same_v<ElementType, Var>)
		{
			if (index < _val.size()) return *std::next(_val.begin(), static_cast<std::ptrdiff_t>(index));

			throw RangeException(IS_VECTOR ? "Vector index out of range" : (IS_LIST ? "List index out of range" : "Deque index out of range"));
		}
		else throw InvalidAccessException("Not a container of Var.");
	}

	void moveCursor(Impl::ElementCursor& cursor, std::size_t position) const override
	{
		Impl::moveCursor(_val, cursor, position);
	}

	using VarHolder::element;

	[[nodiscard]] const Var* element(const Impl::ElementCursor& cursor, std::size_t position) const override
	{
		if constexpr (std::is_same_v<ElementType, Var>)
			return (position < _val.size()) ? &*Impl::cursorIterator(_val, cursor, position) : nullptr;
		else
			throw InvalidAccessException("Not a container of Var.");
	}

private:
	using ElementType = E;

	static constexpr bool IS_VECTOR = std::is_same_v<S<E, A>, std::vector<ElementType>>;
	static constexpr bool IS_LIST = std::is_same_v<S<E, A>, std::list<ElementType>>;
	static constexpr bool IS_DEQUE = std::is_same_v<S<E, A>, std::deque<ElementType>>;

	S<E, A> _val;
};


namespace Impl {


template <TimeValue T>
class TimeVarHolder: public VarHolder
	/// The implementation of VarHolderImpl for DateTime, LocalDateTime and Timestamp.
{
public:
	explicit TimeVarHolder(const T& val) noexcept(std::is_nothrow_copy_constructible_v<T>): _val(val)
	{
	}

	~TimeVarHolder() override = default;

	TimeVarHolder() = delete;
	TimeVarHolder(const TimeVarHolder&) = delete;
	TimeVarHolder& operator=(const TimeVarHolder&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(Int64& val) const override;

	void convert(UInt64& val) const override;

#ifdef POCO_INT64_IS_LONG

	void convert(long long& val) const override;

	void convert(unsigned long long& val) const override;

#endif

	void convert(std::string& val) const override;

	void appendJSON(std::string& json) const override;

	void convert(DateTime& val) const override;

	void convert(LocalDateTime& ldt) const override;

	void convert(Timestamp& ts) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	[[nodiscard]] const T& value() const
	{
		return _val;
	}

	[[nodiscard]] bool isDate() const override
	{
		return true;
	}

	[[nodiscard]] bool isTime() const override
	{
		return true;
	}

	[[nodiscard]] bool isDateTime() const override
	{
		return true;
	}

private:
	[[nodiscard]] Timestamp utcTimestamp() const;
		/// Returns the UTC time of the value; LocalDateTime::timestamp() returns its local time.

	T _val;
};


} // namespace Impl


// The members are in the primary template Impl::TimeVarHolder, which Foundation instantiates: Clang 16
// rejects out-of-line member definitions of a partial specialization with the arguments of the primary
// template, and GCC 12 would not export them (see the sequence holder).
template <Impl::TimeValue T>
class VarHolderImpl<T>: public Impl::TimeVarHolder<T>
	/// The VarHolder for DateTime, LocalDateTime and Timestamp. It converts
	/// the value through its UTC time, to integers as microseconds since the epoch.
{
public:
	using Impl::TimeVarHolder<T>::TimeVarHolder;

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

protected:
	// Declared here so that the Placeholder stores the holder locally (see VarHolder); cloneHolder()
	// copies the value, which is private in Impl::TimeVarHolder, as moveHolder() would.
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return this->cloneHolder(pVarHolder, this->value());
	}
};


template <>
class Foundation_API VarHolderImpl<UUID>: public VarHolder
{
public:
	explicit VarHolderImpl(const UUID& val) noexcept(std::is_nothrow_copy_constructible_v<UUID>): _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;
	VarHolderImpl(const VarHolderImpl&) = delete;
	VarHolderImpl& operator=(const VarHolderImpl&) = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(std::string& val) const override;

	void appendJSON(std::string& json) const override;

	void convert(UUID& val) const override;

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	const UUID& value() const
	{
		return _val;
	}

	bool isUUID() const override
	{
		return true;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::UUID _val;
};


using Vector = std::vector<Var>;
using Deque = std::deque<Var>;
using List = std::list<Var>;
using Array = Vector;


} // namespace Poco::Dynamic


#include "Poco/Dynamic/VarHolderInstantiations.h"


#endif // Foundation_VarHolder_INCLUDED
