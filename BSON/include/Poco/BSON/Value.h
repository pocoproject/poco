//
// Value.h
//
// Library: BSON
// Package: BSON
// Module:  Value
//
// The value rules shared by the in-place callables and the BSON literals, and the Converter
// hook for application types.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Value_INCLUDED
#define BSON_Value_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/DateTime.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <ranges>
#include <ratio>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>


namespace Poco::BSON {


class SubArray;
class SubDocument;
class ValueWriter;

template <std::size_t N>
class NameFilter;


template <typename T>
struct Converter
	/// The hook for application types. A specialization provides one of:
	///     static auto convert(const T& value);
	///         returns an array element of another type, such as a literal bound to the members of value;
	///     static void write(ValueWriter& writer, const T& value);
	///         writes exactly one value, whose type may depend on value at run time.
	/// The primary template converts nothing. A specialization must be declared before the
	/// first use of T as a value. A Converter of a type that this library writes, or of a type
	/// that also has Fields, does not compile.
{
};


namespace Impl {
	// Used by the inline functions of the BSON headers: no part of the public interface.


template <typename R, typename P>
struct MappedRange
	/// The range and the projection of arrayOf(), stored as forwarded.
{
	R range;
	P projection;
};


template <typename D, std::size_t N>
struct Filtered
	/// The view and the filter of filtered().
{
	D source;
	NameFilter<N> filter;
};


template <typename T>
struct LiteralTraits
	/// The properties of a literal type T, without cv and reference; Literal.h specializes it for
	/// Literal and BoundLiteral. The primary template is no literal.
{
	static constexpr bool IS_LITERAL = false;
	static constexpr bool IS_DOCUMENT = false;
		/// The document form; the array form otherwise.
	static constexpr std::optional<std::size_t> FIXED_SIZE = std::nullopt;
		/// The size of the value if every value of T has it.
};


enum class ValueKind: unsigned char
	/// How a value of a type is written.
{
	NONE,               /// not a value
	SCALAR,             /// a value that one element of Writer holds, through writableValue()
	DOCUMENT_VIEW,
	ARRAY_VIEW,
	ELEMENT_VIEW,
	OPTIONAL_VALUE,
	CONDITIONAL,
	VARIANT,
	MAPPED_RANGE,
	CONVERTED,          /// Converter<T>::convert()
	CONVERTER_WRITE,    /// Converter<T>::write()
	FIELDS,
	IN_PLACE_DOCUMENT,
	IN_PLACE_ARRAY,
	PAIR_RANGE,
	RANGE,
	LITERAL_DOCUMENT,   /// a Literal or BoundLiteral of the document form
	LITERAL_ARRAY       /// a Literal or BoundLiteral of the array form
};


template <typename T>
[[nodiscard]] consteval ValueKind valueKind();
	/// Returns how a value of type T, as declared or forwarded, is written.

template <typename T>
[[nodiscard]] consteval bool isValue();

template <typename T>
[[nodiscard]] consteval bool isArrayElement();
	/// A value other than std::optional and when(), whose omission would shift the indexes of an array.

template <typename T>
[[nodiscard]] consteval bool isDocumentSource();

template <typename S>
[[nodiscard]] consteval bool isOmittableSource();
	/// Returns true if S, the content of a std::optional or a when(), is a document source other
	/// than std::optional and when().

template <typename T>
[[nodiscard]] consteval bool isArraySource();


template <typename T>
[[nodiscard]] consteval std::optional<std::size_t> fixedValueSize();
	/// Returns the size of the value of type T if every value of T has it.

template <typename T>
[[nodiscard]] consteval std::optional<ElementType> fixedElementType();
	/// Returns the element type of every value of type T, if all have one.

template <typename V>
[[nodiscard]] consteval bool rejectNullopt();
	/// Does not compile for std::nullopt, with the forms for null and for omission; returns true
	/// otherwise. Called in a static_assert, which GCC evaluates before the next one.


template <typename V>
struct Conditional
	/// The value of when(): V is T& for an lvalue, T for an rvalue.
{
	static constexpr bool LAZY = std::invocable<V&> && !isValue<V&>() && !isDocumentSource<V&>();
		/// value is a callable that returns the content, called only if condition is true.

	bool condition;
	V value;
};


template <typename U>
[[nodiscard]] decltype(auto) writableValue(const U& value);
	/// Returns value itself (const U&) if the value traits of U write it; otherwise the value
	/// written for U, by value; void for a type without a SCALAR mapping.


[[noreturn]] PocoBSON_API void throwNullStringPointer();
	/// Throws the Poco::InvalidArgumentException of a string value that is a null pointer.

[[noreturn]] PocoBSON_API void throwIntegerOutOfRange(Poco::UInt64 value);
	/// Throws the Poco::RangeException of an unsigned value above the largest Int64.

[[noreturn]] PocoBSON_API void throwTimePointOutOfRange();
	/// Throws the Poco::RangeException of a time point outside the range of Poco::Timestamp.


} // namespace Impl


template <typename T>
concept IsValue = Impl::isValue<T>();
	/// A member value of a document: a type of the value kinds of this library, an application
	/// type with a Converter or Fields, a range or an in-place callable. T is the type as declared
	/// or forwarded, so that a char array is told apart from a pointer.

template <typename T>
concept IsArrayElement = Impl::isArrayElement<T>();
	/// A member value other than std::optional and when(): an element of an array.

template <typename R, typename P>
concept IsProjection = std::ranges::input_range<R&> && std::invocable<P&, std::ranges::range_reference_t<R&>> &&
	IsArrayElement<std::invoke_result_t<P&, std::ranges::range_reference_t<R&>>>;
	/// A range and a projection of its elements to array elements, for arrayOf().

template <typename D>
concept IsDocumentSource = Impl::isDocumentSource<D>();
	/// What writeDocument() and SubDocument::extend() take the members from: a DocumentView, a range
	/// of pairs, a type with Fields, an in-place document callable, a literal of the document form,
	/// a type whose Converter<T>::convert() returns one of these, one std::pair of a name and a
	/// member value, or filtered(). An engaged std::optional, or a when() whose condition is true,
	/// of one of these (not of another optional or when()) contributes its members.

template <typename F>
concept IsLazyValue = std::invocable<F&> && (IsArrayElement<std::invoke_result_t<F&>> || Impl::isOmittableSource<std::invoke_result_t<F&>>());
	/// A callable without parameters that returns an array element or a document source other than
	/// std::optional and when(), for when().


//
// inlines
//
namespace Impl {


//
// Value kinds
//
template <typename T>
inline constexpr bool IS_CHARACTER = std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
	std::is_same_v<T, char8_t> || std::is_same_v<T, char16_t> || std::is_same_v<T, char32_t>;
	/// A character type, which is not written as a number.

template <typename T>
inline constexpr bool IS_TIME_POINT = false;

template <typename D>
inline constexpr bool IS_TIME_POINT<std::chrono::time_point<std::chrono::system_clock, D>> = std::is_integral_v<typename D::rep>;
	/// A time point of the system clock with an integral representation.

template <typename T>
inline constexpr bool IS_OPTIONAL = false;

template <typename T>
inline constexpr bool IS_OPTIONAL<std::optional<T>> = true;

template <typename T>
inline constexpr bool IS_ELEMENT_VARIANT = false;

template <typename... A>
inline constexpr bool IS_ELEMENT_VARIANT<std::variant<A...>> = (isArrayElement<A>() && ...);
	/// A std::variant whose alternatives are array elements.

template <typename T>
inline constexpr bool IS_CONDITIONAL = false;

template <typename V>
inline constexpr bool IS_CONDITIONAL<Conditional<V>> = true;

template <typename T>
inline constexpr bool IS_FILTERED = false;

template <typename D, std::size_t N>
inline constexpr bool IS_FILTERED<Filtered<D, N>> = true;

template <typename T>
inline constexpr bool IS_MAPPED_RANGE = false;

template <typename R, typename P>
inline constexpr bool IS_MAPPED_RANGE<MappedRange<R, P>> = true;

template <typename T>
inline constexpr bool IS_NAME_PAIR = false;

template <typename K, typename V>
inline constexpr bool IS_NAME_PAIR<std::pair<K, V>> = std::is_same_v<std::remove_cv_t<K>, std::string> ||
	std::is_same_v<std::remove_cv_t<K>, std::string_view> || std::is_same_v<std::remove_cv_t<K>, const char*> ||
	std::is_same_v<std::remove_cv_t<K>, char*>;
	/// A pair of a name and a value, an element of a range written as a document.

template <typename T>
inline constexpr bool HAS_CONVERT = requires (const T& value) { Converter<T>::convert(value); };

template <typename T>
inline constexpr bool HAS_CONVERTER_WRITE = requires (ValueWriter& writer, const T& value) { Converter<T>::write(writer, value); };


template <typename T>
using ConvertedType = decltype(Converter<T>::convert(std::declval<const T&>()));
	/// The type that Converter<T>::convert() returns.


template <typename I>
using IntegerType = std::conditional_t<IS_CHARACTER<I> || (std::numeric_limits<I>::digits > std::numeric_limits<Poco::UInt64>::digits), void,
	std::conditional_t<(std::numeric_limits<I>::digits <= std::numeric_limits<std::conditional_t<std::is_signed_v<I>, Poco::Int32, Poco::UInt16>>::digits),
		Poco::Int32, Poco::Int64>>;
	/// The type that an integer I is written as: Poco::Int32 for signed integers up to 32 bits and
	/// unsigned ones up to 16 bits, Poco::Int64 for the other integers up to 64 bits; void for
	/// characters and wider integers.


template <typename R>
[[nodiscard]] consteval bool isByteRange()
	/// Returns true for a range of std::byte or unsigned char.
{
	if constexpr (std::ranges::input_range<R>)
	{
		using E = std::remove_cv_t<std::ranges::range_value_t<R>>;
		return std::is_same_v<E, std::byte> || std::is_same_v<E, unsigned char>;
	}
	else
	{
		return false;
	}
}


template <typename U>
[[nodiscard]] consteval bool isScalarType()
	/// Returns true for the SCALAR types other than the byte ranges; U without cv and reference.
{
	if constexpr (std::is_same_v<U, DocumentView> || std::is_same_v<U, ArrayView> || isByteRange<const U&>())
		return false;
	else
		return !std::is_void_v<decltype(writableValue(std::declval<const U&>()))>;
}


template <typename C>
using ConditionalValue = decltype((std::declval<C&>().value));
	/// The value of C, a Conditional, as it is read: const if C is const and holds the value itself.

template <typename C>
using ConditionalContent = typename std::conditional_t<std::remove_cv_t<C>::LAZY, std::invoke_result<ConditionalValue<C>>,
	std::type_identity<ConditionalValue<C>>>::type;
	/// The type that C, a Conditional as it is read, writes: its value, or the result of a lazy value.


template <typename C>
[[nodiscard]] consteval bool hasConditionalContent()
	/// Returns false if the lazy value of C, a Conditional as it is read, cannot be called, as a
	/// mutable lambda held by a const C.
{
	return !std::remove_cv_t<C>::LAZY || std::invocable<ConditionalValue<C>>;
}


template <typename U>
[[nodiscard]] consteval ValueKind classKind()
	/// The kind of the views.
{
	if constexpr (std::is_same_v<U, DocumentView>) return ValueKind::DOCUMENT_VIEW;
	else if constexpr (std::is_same_v<U, ArrayView>) return ValueKind::ARRAY_VIEW;
	else if constexpr (std::is_same_v<U, ElementView>) return ValueKind::ELEMENT_VIEW;
	else return ValueKind::NONE;
}


template <typename C>
[[nodiscard]] consteval ValueKind coreKind()
	/// The kind of the types that this library writes; C without reference, const if it is read
	/// as const.
{
	using U = std::remove_cv_t<C>;
	if constexpr (isScalarType<U>())
		return ValueKind::SCALAR;
	else if constexpr (IS_OPTIONAL<U>)
		return isArrayElement<typename U::value_type>() ? ValueKind::OPTIONAL_VALUE : ValueKind::NONE;
	else if constexpr (IS_CONDITIONAL<U>)
	{
		if constexpr (hasConditionalContent<C>())
			return isArrayElement<ConditionalContent<C>>() ? ValueKind::CONDITIONAL : ValueKind::NONE;
		else
			return ValueKind::NONE;
	}
	else if constexpr (IS_ELEMENT_VARIANT<U>)
		return ValueKind::VARIANT;
	else if constexpr (IS_MAPPED_RANGE<U>)
		return IsProjection<decltype((std::declval<C&>().range)), decltype((std::declval<C&>().projection))> ?
			ValueKind::MAPPED_RANGE : ValueKind::NONE;
	else if constexpr (LiteralTraits<U>::IS_LITERAL)
		return LiteralTraits<U>::IS_DOCUMENT ? ValueKind::LITERAL_DOCUMENT : ValueKind::LITERAL_ARRAY;
	else
		return classKind<U>();
}


template <typename R>
[[nodiscard]] consteval ValueKind rangeKind()
	/// The kind of a range that is not a byte range; R is an lvalue reference.
{
	using E = std::remove_cv_t<std::ranges::range_value_t<R>>;
	if constexpr (std::is_same_v<E, std::remove_cvref_t<R>>)
		return ValueKind::NONE;
	else if constexpr (IS_NAME_PAIR<E>)
		return isValue<typename E::second_type>() ? ValueKind::PAIR_RANGE : ValueKind::NONE;
	else
		return isArrayElement<E>() ? ValueKind::RANGE : ValueKind::NONE;
}


template <typename R>
[[nodiscard]] consteval ValueKind genericKind()
	/// The kind of a byte range, a callable or a range; R is an lvalue reference.
{
	if constexpr (isByteRange<R>())
	{
		// A non-contiguous range of bytes is neither binary data nor an array.
		return std::ranges::contiguous_range<R> && std::ranges::sized_range<R> ? ValueKind::SCALAR : ValueKind::NONE;
	}
	else if constexpr (std::invocable<R, SubDocument&> && !std::invocable<R, SubArray&>)
	{
		return ValueKind::IN_PLACE_DOCUMENT;
	}
	else if constexpr (std::invocable<R, SubArray&> && !std::invocable<R, SubDocument&>)
	{
		return ValueKind::IN_PLACE_ARRAY;
	}
	else if constexpr (std::ranges::input_range<R>)
	{
		return rangeKind<R>();
	}
	else
	{
		return ValueKind::NONE;
	}
}


template <typename T>
consteval ValueKind valueKind()
{
	using U = std::remove_cvref_t<T>;
	constexpr bool CONVERT = HAS_CONVERT<U>;
	constexpr bool WRITE = HAS_CONVERTER_WRITE<U>;
	constexpr bool TABLE = HAS_FIELDS<U>;
	if constexpr ((CONVERT && WRITE) || ((CONVERT || WRITE) && TABLE))
		return ValueKind::NONE;
	else if constexpr (coreKind<std::remove_reference_t<T>>() != ValueKind::NONE)
		return CONVERT || WRITE || TABLE ? ValueKind::NONE : coreKind<std::remove_reference_t<T>>();
	else if constexpr (CONVERT)
		return isArrayElement<ConvertedType<U>>() ? ValueKind::CONVERTED : ValueKind::NONE;
	else if constexpr (WRITE)
		return ValueKind::CONVERTER_WRITE;
	else if constexpr (TABLE)
		return ValueKind::FIELDS;
	else
		return genericKind<std::remove_reference_t<T>&>();
}


template <typename T>
consteval bool isValue()
{
	return valueKind<T>() != ValueKind::NONE;
}


template <typename T>
consteval bool isArrayElement()
{
	constexpr ValueKind KIND = valueKind<T>();
	return KIND != ValueKind::NONE && KIND != ValueKind::OPTIONAL_VALUE && KIND != ValueKind::CONDITIONAL;
}


[[nodiscard]] consteval bool isDocumentKind(ValueKind kind)
	/// Returns true for the kinds written as a document.
{
	return kind == ValueKind::DOCUMENT_VIEW || kind == ValueKind::FIELDS || kind == ValueKind::IN_PLACE_DOCUMENT ||
		kind == ValueKind::PAIR_RANGE || kind == ValueKind::LITERAL_DOCUMENT;
}


[[nodiscard]] consteval bool isArrayKind(ValueKind kind)
	/// Returns true for the kinds written as an array.
{
	return kind == ValueKind::ARRAY_VIEW || kind == ValueKind::IN_PLACE_ARRAY || kind == ValueKind::RANGE ||
		kind == ValueKind::MAPPED_RANGE || kind == ValueKind::LITERAL_ARRAY;
}


template <typename S>
consteval bool isOmittableSource()
{
	using U = std::remove_cvref_t<S>;
	return !IS_OPTIONAL<U> && !IS_CONDITIONAL<U> && isDocumentSource<S>();
}


template <typename T>
consteval bool isDocumentSource()
{
	using C = std::remove_reference_t<T>;
	using U = std::remove_cv_t<C>;
	constexpr ValueKind KIND = valueKind<T>();
	if constexpr (IS_OPTIONAL<U>)
		return isOmittableSource<typename U::value_type&>();
	else if constexpr (IS_CONDITIONAL<U>)
	{
		if constexpr (hasConditionalContent<C>())
			return isOmittableSource<ConditionalContent<C>>();
		else
			return false;
	}
	else if constexpr (IS_NAME_PAIR<U>)
		return isValue<typename U::second_type&>();
	else if constexpr (IS_FILTERED<U>)
		return true;
	else if constexpr (KIND == ValueKind::CONVERTED)
		return isDocumentSource<ConvertedType<U>>();
	else
		return isDocumentKind(KIND);
}


template <typename T>
consteval bool isArraySource()
{
	constexpr ValueKind KIND = valueKind<T>();
	return isArrayKind(KIND) && KIND != ValueKind::IN_PLACE_ARRAY && KIND != ValueKind::LITERAL_ARRAY;
}


template <typename T>
using WritableType = std::remove_cvref_t<decltype(writableValue(std::declval<const std::remove_cvref_t<T>&>()))>;
	/// The type that writableValue() returns for a value of type T, of the kind SCALAR.


template <typename T>
consteval std::optional<std::size_t> fixedValueSize()
{
	using U = std::remove_cvref_t<T>;
	constexpr ValueKind KIND = valueKind<T>();
	if constexpr (KIND == ValueKind::SCALAR)
	{
		if constexpr (HAS_FIXED_SIZE<WritableType<T>>)
			return ValueTraits<WritableType<T>>::FIXED_SIZE;
		else
			return std::nullopt;
	}
	else if constexpr (KIND == ValueKind::LITERAL_DOCUMENT || KIND == ValueKind::LITERAL_ARRAY)
	{
		return LiteralTraits<U>::FIXED_SIZE;
	}
	else
	{
		return std::nullopt;
	}
}


template <typename T>
consteval std::optional<ElementType> fixedElementType()
{
	constexpr ValueKind KIND = valueKind<T>();
	if constexpr (KIND == ValueKind::SCALAR)
		return ValueTraits<WritableType<T>>::TYPE;
	else if constexpr (isDocumentKind(KIND))
		return ElementType::DOCUMENT;
	else if constexpr (isArrayKind(KIND))
		return ElementType::ARRAY;
	else
		return std::nullopt;
}


template <typename V>
consteval bool rejectNullopt()
{
	static_assert(!std::is_same_v<std::remove_cvref_t<V>, std::nullopt_t>,
		"std::nullopt is not a value: write nullptr for null, or an empty std::optional to omit the member");
	return true;
}


//
// Conversions
//
template <std::size_t N>
[[nodiscard]] std::string_view charArrayView(const char (&value)[N]) noexcept
	/// The characters before the first null character, or all N.
{
	return {std::ranges::begin(value), std::ranges::find(value, '\0')};
}


template <typename I>
[[nodiscard]] Poco::Int64 toInt64(I value)
{
	if (!std::in_range<Poco::Int64>(value))
		throwIntegerOutOfRange(static_cast<Poco::UInt64>(value));
	return static_cast<Poco::Int64>(value);
}


template <typename D>
[[nodiscard]] Poco::Timestamp timestampFromTimePoint(const std::chrono::time_point<std::chrono::system_clock, D>& timePoint)
	/// Returns the time point with its milliseconds truncated toward zero, as BSON stores them.
{
	// Checked in floating point, which does not overflow, so that the integer conversions below do not.
	constexpr double LIMIT = static_cast<double>(std::numeric_limits<Poco::Timestamp::TimeVal>::max());
	const std::chrono::duration<double, std::micro> microseconds = timePoint.time_since_epoch();
	if (!(microseconds.count() > -LIMIT && microseconds.count() < LIMIT))
		throwTimePointOutOfRange();
	const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(timePoint.time_since_epoch());
	return Poco::Timestamp(milliseconds.count() * Poco::Timespan::MILLISECONDS);
}


template <typename U>
decltype(auto) writableValue(const U& value)
{
	if constexpr (HAS_WRITE_TRAITS<U>)
	{
		return (value);
	}
	else if constexpr (std::is_integral_v<U>)
	{
		// No return for the integers that IntegerType rejects: void.
		if constexpr (std::is_same_v<IntegerType<U>, Poco::Int32>)
			return static_cast<Poco::Int32>(value);
		else if constexpr (std::is_same_v<IntegerType<U>, Poco::Int64>)
			return toInt64(value);
	}
	else if constexpr (std::is_same_v<U, float>)
	{
		return static_cast<double>(value);
	}
	else if constexpr (std::is_same_v<U, const char*> || std::is_same_v<U, char*>)
	{
		if (value == nullptr)
			throwNullStringPointer();
		return std::string_view(value);
	}
	else if constexpr (std::is_bounded_array_v<U> && std::is_same_v<std::remove_extent_t<U>, char>)
	{
		return charArrayView(value);
	}
	else if constexpr (std::is_same_v<U, std::string>)
	{
		return std::string_view(value);
	}
	else if constexpr (std::is_same_v<U, Poco::DateTime>)
	{
		return value.timestamp();
	}
	else if constexpr (IS_TIME_POINT<U>)
	{
		return timestampFromTimePoint(value);
	}
	else if constexpr (std::is_same_v<U, Binary>)
	{
		return BinaryValue{std::span<const unsigned char>(value.buffer().begin(), value.buffer().size()), value.subtype()};
	}
	else if constexpr (std::is_same_v<U, RegularExpression>)
	{
		return RegularExpressionValue{value.getPattern(), value.getOptions()};
	}
	else if constexpr (std::is_same_v<U, JavaScriptCode>)
	{
		return JavaScriptCodeValue{value.getCode()};
	}
	else if constexpr (std::is_same_v<U, BSONTimestamp>)
	{
		return EncodedTimestamp{encodeTimestamp(value)};
	}
	else if constexpr (std::is_same_v<U, std::monostate>)
	{
		return nullptr;
	}
	else if constexpr (isByteRange<const U&>())
	{
		// unsigned char may alias the bytes of std::byte.
		const auto* pData = reinterpret_cast<const unsigned char*>(std::ranges::data(value));
		return BinaryValue{std::span<const unsigned char>(pData, std::ranges::size(value)), Binary::SUBTYPE_GENERIC};
	}
}


} // namespace Impl


} // namespace Poco::BSON


#endif // BSON_Value_INCLUDED
