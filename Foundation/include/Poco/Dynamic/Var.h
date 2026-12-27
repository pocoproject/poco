//
// Var.h
//
// Library: Foundation
// Package: Dynamic
// Module:  Var
//
// Definition of the Var class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Var_INCLUDED
#define Foundation_Var_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/SharedPtr.h"
#include "Poco/Types.h"
#include "Poco/ValueTypeId.h"
#include "Poco/Dynamic/VarHolder.h"
#include "Poco/Dynamic/VarIterator.h"
#include <cmath>
#include <compare>
#include <concepts>
#include <cstddef>
#include <typeinfo>
#include <map>
#include <set>
#include <string_view>
#include <type_traits>
#include <utility>
#include <algorithm>
#include <vector>
#include <list>
#include <deque>



namespace Poco::Dynamic {


template <typename K, typename M, typename S>
class Struct;


namespace Impl {


template <typename T>
concept IsStoredAsString = std::same_as<std::decay_t<T>, char*> || std::same_as<std::decay_t<T>, const char*> ||
	std::same_as<std::remove_cv_t<T>, std::string_view>;
	/// A character pointer, a character array or a std::string_view,
	/// which Var stores as a std::string (see Var(const char*), Var(std::string_view)).


template <typename T>
concept IsMovableIntoVar = std::same_as<T, std::remove_cvref_t<T>> &&
	!std::same_as<T, Var> && !std::is_pointer_v<T> && !std::is_null_pointer_v<T> && !std::is_array_v<T> &&
	!IsStoredAsString<T> && !requires (const T& value) { value.operator Var(); };
	/// The type of an rvalue that Var(T&&) and operator = (T&&) move into a Var:
	/// a deduced T that is neither a reference nor const, and not a Var, a pointer,
	/// std::nullptr_t, an array, a std::string_view or a type with a conversion operator to Var.


template <typename T>
inline constexpr bool IS_VAR_SEQUENCE =
	std::is_same_v<T, std::vector<Var>> || std::is_same_v<T, std::list<Var>> || std::is_same_v<T, std::deque<Var>>;
	/// True for std::vector<Var>, std::list<Var> and std::deque<Var>, whose
	/// elements operator = (const T&) replaces with assignSequence().


template <typename T>
inline constexpr bool IS_VAR_CONTAINER = IS_VAR_SEQUENCE<T>;
	/// True for the containers of Var that operator = (const T&) assigns in place:
	/// the sequences of IS_VAR_SEQUENCE and every Struct instantiation, which is copy assigned.


template <typename K, typename M, typename S>
inline constexpr bool IS_VAR_CONTAINER<Struct<K, M, S>> = true;


template <typename T>
concept IsStringOperand = !std::is_arithmetic_v<T> && !std::is_null_pointer_v<T> &&
	std::convertible_to<const T&, std::string_view>;
	/// A string operand of the arithmetic and comparison operators of Var: std::string,
	/// a C string, a character array, std::string_view or a type that converts to it.


template <typename T>
concept HasVarTypeId = VarHolder::holderTypeId<VarHolderImpl<T>, T>() != Poco::Impl::TYPE_ID_OTHER;
	/// A type that Var recognizes by a type id (see VarHolder::holderTypeId()). Unlike
	/// Placeholder::holderTypeId(), it does not depend on the small object optimization,
	/// so that the operators of Var are the same in every build.


template <typename T>
concept HasOperandTypeId = HasVarTypeId<T> &&
	!(VarHolder::holderTypeId<VarHolderImpl<T>, T>() >= static_cast<unsigned char>(Poco::Impl::ValueTypeId::BSON_OBJECT_ID) &&
	VarHolder::holderTypeId<VarHolderImpl<T>, T>() <= static_cast<unsigned char>(Poco::Impl::ValueTypeId::BSON_MAX_KEY));
	/// A type that Var recognizes by a type id and takes as an operand: not a BSON value
	/// class, which converts only to its Extended JSON text, so that var == id would compare texts.


template <typename T>
concept IsVarOperand = !std::same_as<std::remove_cv_t<T>, Var> &&
	(std::is_arithmetic_v<T> || std::is_enum_v<T> || IsStringOperand<T> || HasOperandTypeId<T>);
	/// The type of an operand of the arithmetic and comparison operators of Var
	/// that is not a Var: a number, an enumeration, a string or a type that Var
	/// recognizes by a type id and converts.
	/// The operators treat it as a Var holding it, a string as a Var holding a std::string
	/// (see operandOf()). A comparison with an operand of another type that converts to Var,
	/// for example through a conversion operator, uses the operators that take a Var; for
	/// arithmetic with another type, see IsValueOperand.


template <typename T>
concept IsScopedEnum = std::is_enum_v<T> && !std::convertible_to<T, std::underlying_type_t<T>>;
	/// A scoped enumeration, which is not an arithmetic operand, as in C++.


template <typename T>
concept IsVarLeftOperand = (std::is_arithmetic_v<T> || std::is_enum_v<T> || IsStringOperand<T>) && IsVarOperand<T> &&
	!IsScopedEnum<T>;
	/// The type of the left operand of an arithmetic operator with a Var right operand:
	/// a number, an unscoped enumeration or a string. Other types are excluded, so that the operators of types
	/// associated with Var, such as iterators of containers of Var, stay unambiguous.


template <typename T>
concept IsValueOperand = !std::same_as<std::remove_cv_t<T>, Var> && !std::is_arithmetic_v<T> && !std::is_enum_v<T> &&
	!IsStringOperand<T>;
	/// The type of an operand of the arithmetic operators of Var that is not a Var, a number, an
	/// enumeration or a string, such as a Timestamp. Arithmetic with it is the operation of its type
	/// in C++ on the value that the Var converts to; without that conversion or operation, it is not
	/// an operand.


template <typename T>
concept HasAddition = requires (const T& left, const T& right) { Var(left + right); };
	/// A type for which C++ defines left + right with a result that a Var holds.


template <typename T>
concept HasSubtraction = requires (const T& left, const T& right) { Var(left - right); };
	/// A type for which C++ defines left - right with a result that a Var holds.


template <typename T>
concept HasMultiplication = requires (const T& left, const T& right) { Var(left * right); };
	/// A type for which C++ defines left * right with a result that a Var holds.


template <typename T>
concept HasDivision = requires (const T& left, const T& right) { Var(left / right); };
	/// A type for which C++ defines left / right with a result that a Var holds.


template <typename T>
concept HasModulo = requires (const T& left, const T& right) { Var(left % right); };
	/// A type for which C++ defines left % right with a result that a Var holds.


template <typename T>
concept IsVarAssignmentTarget = isNumericType<T>() && ConvertsFromVar<T>;
	/// The built-in type of the left operand of a compound assignment operator
	/// with a Var right operand: an arithmetic type other than bool to which a Var converts.


template <typename T>
concept IsIntegerIndex = std::integral<T> && IsNumericValue<T>;
	/// An integer type other than bool and the character types, which operator [] of Var
	/// takes as the index of an array or the key of a struct with integer keys.


template <typename T>
concept IsVarIndex = IsIntegerIndex<T> || IsStringOperand<T>;
	/// The type of an index of an array or a key of a struct that operator [] of Var takes.


template <typename T>
concept IsRejectedVarIndex = std::is_arithmetic_v<T> && !IsIntegerIndex<T>;
	/// A floating-point type, bool or a character type, for which operator [] of Var is deleted.


template <IsIntegerIndex T>
[[nodiscard]] std::size_t indexOf(T n)
	/// Returns n as the index that operator [] of Var passes to the holder.
	/// Throws a RangeException if n is negative or does not fit into std::size_t.
{
	if (!std::in_range<std::size_t>(n)) throw RangeException("Index out of range");
	return static_cast<std::size_t>(n);
}


template <typename T>
[[nodiscard]] Var operandOf(const T& value);
	/// Returns the Var that the operators of Var use for the operand value:
	/// a Var holding a std::string for a string operand, otherwise Var(value).


template <typename F, typename G>
[[nodiscard]] std::partial_ordering compareFloatingPoint(F left, G right)
	/// Compares two floating-point numbers in the order of Var: a NaN follows every
	/// other number and is equivalent to every NaN.
{
	const bool leftIsNaN = std::isnan(left);
	const bool rightIsNaN = std::isnan(right);
	if (leftIsNaN || rightIsNaN) return leftIsNaN <=> rightIsNaN;
	return left <=> right;
}


enum class Operation: unsigned char
	/// The arithmetic operations of Var.
{
	ADD,
	SUBTRACT,
	MULTIPLY,
	DIVIDE,
	MODULO
};


} // namespace Impl


class Foundation_API Var
	/// Var allows to store data of different types and to convert between these types transparently.
	/// Var puts forth the best effort to provide intuitive and reasonable conversion semantics and prevent
	/// unexpected data loss, particularly when performing narrowing or signedness conversions of numeric data types.
	///
	/// An attempt to convert or extract from a non-initialized ("empty") Var variable shall result
	/// in an exception being thrown.
	///
	/// Loss of signedness is not allowed for numeric values. This means that if an attempt is made to convert
	/// the internal value which is a negative signed integer to an unsigned integer type storage, a RangeException is thrown.
	/// Overflow is not allowed, so if the internal value is a larger number than the target numeric type size can accommodate,
	/// a RangeException is thrown.
	///
	/// Precision loss, such as in conversion from floating-point types to integers or from double to float on platforms
	/// where they differ in size (provided internal actual value fits in float min/max range), is allowed.
	/// An integer converts to a floating-point type only if the result is exact; otherwise a RangeException is thrown.
	///
	/// A char is an unsigned integer (0 to 255) on every platform: isInteger() and isNumeric() are true,
	/// isSigned() is false, and the operators compute and compare with it as with a number. It converts
	/// to a std::string as a one-character string. A bool is not numeric: isInteger(), isSigned() and
	/// isNumeric() are false for it, while it converts to numbers.
	///
	/// String truncation is allowed -- it is possible to convert between string and character when string length is
	/// greater than 1. An empty string gets converted to the char '\0', a non-empty string is truncated to the first character.
	///
	/// Boolean conversion is performed as follows:
	///
	/// A string value "false" (not case sensitive), "0" or "" (empty string) can be converted to a boolean value false,
	/// any other string not being false by the above criteria evaluates to true (e.g: "hi" -> true).
	/// Numbers equal to 0 are false, everything else is true.
	///
	/// In a condition and as an operand of the logical operators '!', '&&' and '||', a Var converts
	/// to bool as convert<bool>() does.
	///
	/// The arithmetic operators ('+', '-', '*', '/', '%' and their compound assignments) compute with
	/// numbers, bools and enumerations as C++ does: the result has the type that C++ gives the
	/// operation, and an integer result has the exact value, as an Int64 or a UInt64 if that type
	/// does not hold it; otherwise a RangeException is thrown. Integer division and modulo by zero
	/// throw an InvalidArgumentException. Of a number and a string, the operand that is not a Var,
	/// or the left one of two Vars, decides: a number computes with the string parsed as a number
	/// (Var("3") * 2 is 6), a string concatenates with '+' (Var(5) + "3" is "53"). An empty operand
	/// throws an InvalidAccessException.
	///
	/// Two Vars compare in a strict weak order, so that std::sort(), std::set and std::map need no
	/// comparator: by kind (empty, bool, number, string, date and time, other), then by value. A
	/// string that is the text a Var gives for a number or a bool compares as that number or bool:
	/// Var("3") == Var(3) and Var("10") > Var("9"), unlike two std::string values.
	///
	/// In a comparison with a value that is not a Var, two numbers compare by value (Var(2.5) == 2
	/// is false); otherwise the Var converts to the type of the value (Var("3") == 3,
	/// Var("10") < "9"). If the Var is empty or does not convert, the operands are unordered: ==, <,
	/// <=, > and >= are false and != is true.
	///
	/// The POCO Dynamic Values User Guide describes the conversions, the operators and the order of
	/// two Vars in detail.
	///
	/// A Var can be created from and converted to a value of any type for which a specialization of
	/// VarHolderImpl is available. For supported types, see VarHolder documentation.
	///
	/// Copy assignment leaves the Var unchanged if it throws, also when the source is part of the
	/// Var (v = v["a"]). Where the Var holds a DynamicStruct, a Struct<int>, a std::vector<Var>,
	/// std::list<Var> or std::deque<Var> and the source is a value or a Var of the same type (from a
	/// Var, also a Pair), and neither is part of the other, the elements of the held value are replaced
	/// in place instead (not with POCO_NO_SOO), so that a struct reuses its nodes and a vector keeps
	/// its capacity: if copying an element throws, the Var holds a valid value that may be partly assigned.
{
public:
	using Ptr = SharedPtr<Var>;
	using Iterator = VarIterator;
	using ConstIterator = ConstVarIterator;

	Var();
		/// Creates an empty Var.

	template <typename T>
		requires (!Impl::IsStoredAsString<T>)
	Var(const T& val)
		/// Creates the Var from the given value.
		/// The conversion is implicit.
	{
		construct(val);
	}

	template <Impl::IsMovableIntoVar T>
	Var(T&& val)
		/// Creates the Var from the given rvalue, which is moved into the Var,
		/// or copied if T is not move constructible.
		/// The conversion is implicit.
	{
		moveIn(std::forward<T>(val));
	}

	Var(const char* pVal);
		/// Creates the Var holding a std::string copy of the null-terminated string pVal.
		/// A char* and a character array are stored the same way.
		/// The conversion is implicit.
		///
		/// Throws an InvalidArgumentException if pVal is null.

	Var(std::string_view val);
		/// Creates the Var holding a std::string copy of val.
		/// The conversion is implicit.

	Var(std::nullptr_t) = delete;
		/// A Var does not hold a null pointer; Var() creates an empty Var.

	Var(const Var& other);
		/// Copy constructor.

	Var(Var&& other) noexcept;
		/// Move constructor. Leaves other empty.

	~Var() = default;
		/// Destroys the Var.

	void swap(Var& other) noexcept;
		/// Swaps the content of the this Var with the other Var.
		/// Neither Var may contain the other, as an element of an array or a struct does.

	[[nodiscard]] ConstIterator begin() const;
		/// Returns the const iterator at the first element (see BasicVarIterator).
		/// Throws InvalidAccessException if the Var is empty or a string.

	[[nodiscard]] ConstIterator end() const;
		/// Returns the const iterator at the end.
		/// Throws InvalidAccessException if the Var is empty or a string.

	[[nodiscard]] Iterator begin();
		/// Returns the iterator at the first element (see BasicVarIterator).
		/// Throws InvalidAccessException if the Var is empty or a string.

	[[nodiscard]] Iterator end();
		/// Returns the iterator at the end.
		/// Throws InvalidAccessException if the Var is empty or a string.

	template <typename T>
	void convert(T& val) const
		/// Invoke this method to perform a safe conversion.
		///
		/// Example usage:
		///     Var any("42");
		///     int i;
		///     any.convert(i);
		///
		/// Throws a RangeException if the value does not fit
		/// into the result variable.
		/// Throws a BadCastException if the type held has no
		/// conversion to T.
		/// Throws InvalidAccessException if Var is empty.
	{
		VarHolder* pHolder = content();

		if (pHolder == nullptr)
			throwEmptyConversion();

		pHolder->convert(val);
	}

	template <typename T>
	[[nodiscard]] T convert() const
		/// Invoke this method to perform a safe conversion.
		///
		/// Example usage:
		///     Var any("42");
		///     int i = any.convert<int>();
		///
		/// Throws a RangeException if the value does not fit
		/// into the result variable.
		/// Throws a BadCastException if the type held has no
		/// conversion to T.
		/// Throws InvalidAccessException if Var is empty.
	{
		const VarHolderImpl<T>* pHolderImpl = holderOf<T>();
		if (pHolderImpl != nullptr)
			return pHolderImpl->value();

		VarHolder* pHolder = content();

		if (pHolder == nullptr)
			throwEmptyConversion();

		T result;
		pHolder->convert(result);
		return result;
	}

	template <typename T>
		requires (!std::same_as<std::remove_cv_t<T>, std::string_view> && !std::is_pointer_v<T> &&
			!std::is_null_pointer_v<T>)
	[[nodiscard]] operator T () const
		/// Safe conversion operator for implicit type
		/// conversions. If the requested type T is same as the
		/// type being held, the operation performed is direct
		/// extraction, otherwise it is the conversion of the value
		/// from type currently held to the one requested.
		///
		/// A Var does not convert implicitly to std::string_view, to a pointer or to
		/// std::nullptr_t.
		///
		/// Throws a RangeException if the value does not fit
		/// into the result variable.
		/// Throws a BadCastException if the type held has no
		/// conversion to T.
		/// Throws InvalidAccessException if Var is empty.
	{
		return convert<T>();
	}

	template <typename T>
	[[nodiscard]] const T& extract() const
		/// Returns a const reference to the actual value.
		///
		/// Must be instantiated with the exact type of
		/// the stored value, otherwise a BadCastException
		/// is thrown.
		/// Throws InvalidAccessException if Var is empty.
	{
		const VarHolderImpl<T>* pHolderImpl = holderOf<T>();
		if (pHolderImpl != nullptr)
			return pHolderImpl->value();

		throwExtractError(content(), typeid(T));
	}

	template <typename T>
	[[nodiscard]] T& extract()
		/// Returns a reference to the actual value, through which
		/// the value can be changed. Use it to change a value in place
		/// instead of copying it out, changing the copy and assigning it back.
		///
		/// Must be instantiated with the exact type of
		/// the stored value, otherwise a BadCastException
		/// is thrown.
		/// Throws InvalidAccessException if Var is empty.
	{
		return const_cast<T&>(std::as_const(*this).extract<T>());
	}

	template <typename T>
	[[nodiscard]] const T* extractIf() const noexcept
		/// Returns a pointer to the value if the Var holds a T, otherwise nullptr.
		/// Like extract(), it requires the exact type of the stored value.
	{
		const VarHolderImpl<T>* pHolderImpl = holderOf<T>();
		return pHolderImpl != nullptr ? &pHolderImpl->value() : nullptr;
	}

	template <typename T, typename... Args>
		requires std::same_as<T, std::remove_cvref_t<T>> && (!std::is_pointer_v<T>) && (!std::is_array_v<T>) &&
			(!std::same_as<T, Var>)
	T& emplace(Args&&... args)
		/// Replaces the content with a T constructed from args and
		/// returns a reference to it. The arguments may refer to the
		/// current content. If the construction throws, the Var is unchanged.
		/// Use it instead of constructing a temporary T and assigning it to the Var.
	{
		static_assert(!Impl::IsStoredAsString<T>, "emplace() of a string view can dangle; use emplace<std::string>()");
		T value(std::forward<Args>(args)...);
		// Nothing can throw after the old content is destroyed: the value is already taken out,
		// and a locally stored holder is built from it without an exception.
		if constexpr (std::is_nothrow_constructible_v<VarHolderImpl<T>, T&&> && Placeholder<VarHolder>::storesLocally<VarHolderImpl<T>, T>())
		{
			clear();
			moveIn(std::move(value));
		}
		else
		{
			Var tmp;
			tmp.moveIn(std::move(value));
			_placeholder.moveFrom(tmp._placeholder);
		}
		return extract<T>();
	}

	template <typename T>
		requires (!Impl::IsStoredAsString<T> && !std::is_null_pointer_v<T>)
	Var& operator = (const T& other)
		/// Assignment operator for assigning POD to Var.
		/// A Var does not hold a null pointer; v = {} and clear() empty a Var.
	{
		replace(other);
		return *this;
	}

	template <Impl::IsMovableIntoVar T>
	Var& operator = (T&& other)
		/// Assignment operator that moves the given rvalue into the Var.
	{
		replace(std::forward<T>(other));
		return *this;
	}

	template <Impl::IsStoredAsString T>
	Var& operator = (const T& other)
		/// Assigns a std::string copy of the characters of a C string,
		/// a character array or a std::string_view, as Var(const char*)
		/// and Var(std::string_view) store them.
		///
		/// Throws an InvalidArgumentException if other is a null pointer.
	{
		if constexpr (std::is_pointer_v<T>)
			replace(copyOf(other));
		else
			replace(std::string(other));
		return *this;
	}

	[[nodiscard]] bool operator ! () const;
		/// Logical NOT operator.

	Var& operator = (const Var& other);
		/// Assignment operator specialization for Var

	Var& operator = (Var&& other) noexcept;
		/// Move assignment operator. Unless other is this Var, it is left empty.

	[[nodiscard]] Var operator + (const Var& other) const;
		/// Returns the sum of two numbers or, if this Var holds a string, the concatenation
		/// of the string conversions (see the class documentation for the rules and the exceptions).

	template <Impl::IsVarLeftOperand T>
	[[nodiscard]] Var operator + (const T& other) const
		/// Returns *this + Var(other), where other drives.
	{
		return calculate(*this, Impl::Operation::ADD, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasAddition<T>
	[[nodiscard]] Var operator + (const T& other) const
		/// Returns convert<T>() + other, the operation of T.
	{
		return convert<T>() + other;
	}

	template <Impl::IsValueOperand T>
	Var operator + (const T& other) const = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var operator + (const T& other) const = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	[[nodiscard]] Var operator - (const Var& other) const;
		/// Returns the difference of two numbers.

	template <Impl::IsVarLeftOperand T>
	[[nodiscard]] Var operator - (const T& other) const
		/// Returns *this - Var(other), where other drives.
	{
		return calculate(*this, Impl::Operation::SUBTRACT, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasSubtraction<T>
	[[nodiscard]] Var operator - (const T& other) const
		/// Returns convert<T>() - other, the operation of T.
	{
		return convert<T>() - other;
	}

	template <Impl::IsValueOperand T>
	Var operator - (const T& other) const = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var operator - (const T& other) const = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	[[nodiscard]] Var operator * (const Var& other) const;
		/// Returns the product of two numbers.

	template <Impl::IsVarLeftOperand T>
	[[nodiscard]] Var operator * (const T& other) const
		/// Returns *this * Var(other), where other drives.
	{
		return calculate(*this, Impl::Operation::MULTIPLY, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasMultiplication<T>
	[[nodiscard]] Var operator * (const T& other) const
		/// Returns convert<T>() * other, the operation of T.
	{
		return convert<T>() * other;
	}

	template <Impl::IsValueOperand T>
	Var operator * (const T& other) const = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var operator * (const T& other) const = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	[[nodiscard]] Var operator / (const Var& other) const;
		/// Returns the quotient of two numbers.

	template <Impl::IsVarLeftOperand T>
	[[nodiscard]] Var operator / (const T& other) const
		/// Returns *this / Var(other), where other drives.
	{
		return calculate(*this, Impl::Operation::DIVIDE, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasDivision<T>
	[[nodiscard]] Var operator / (const T& other) const
		/// Returns convert<T>() / other, the operation of T.
	{
		return convert<T>() / other;
	}

	template <Impl::IsValueOperand T>
	Var operator / (const T& other) const = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var operator / (const T& other) const = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	[[nodiscard]] Var operator % (const Var& other) const;
		/// Returns the remainder of the division of two numbers.

	template <Impl::IsVarLeftOperand T>
	[[nodiscard]] Var operator % (const T& other) const
		/// Returns *this % Var(other), where other drives.
	{
		return calculate(*this, Impl::Operation::MODULO, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasModulo<T>
	[[nodiscard]] Var operator % (const T& other) const
		/// Returns convert<T>() % other, the operation of T.
	{
		return convert<T>() % other;
	}

	template <Impl::IsValueOperand T>
	Var operator % (const T& other) const = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var operator % (const T& other) const = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	Var& operator += (const Var& other);
		/// Assigns *this + other to this Var. If it throws, this Var is unchanged.

	template <Impl::IsVarLeftOperand T>
	Var& operator += (const T& other)
		/// Assigns *this + Var(other) to this Var, where other drives.
	{
		return assignResult(Impl::Operation::ADD, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasAddition<T>
	Var& operator += (const T& other)
		/// Assigns convert<T>() + other, the operation of T, to this Var.
	{
		return *this = convert<T>() + other;
	}

	template <Impl::IsValueOperand T>
	Var& operator += (const T& other) = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var& operator += (const T& other) = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	Var& operator -= (const Var& other);
		/// Assigns *this - other to this Var. If it throws, this Var is unchanged.

	template <Impl::IsVarLeftOperand T>
	Var& operator -= (const T& other)
		/// Assigns *this - Var(other) to this Var, where other drives.
	{
		return assignResult(Impl::Operation::SUBTRACT, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasSubtraction<T>
	Var& operator -= (const T& other)
		/// Assigns convert<T>() - other, the operation of T, to this Var.
	{
		return *this = convert<T>() - other;
	}

	template <Impl::IsValueOperand T>
	Var& operator -= (const T& other) = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var& operator -= (const T& other) = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	Var& operator *= (const Var& other);
		/// Assigns *this * other to this Var. If it throws, this Var is unchanged.

	template <Impl::IsVarLeftOperand T>
	Var& operator *= (const T& other)
		/// Assigns *this * Var(other) to this Var, where other drives.
	{
		return assignResult(Impl::Operation::MULTIPLY, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasMultiplication<T>
	Var& operator *= (const T& other)
		/// Assigns convert<T>() * other, the operation of T, to this Var.
	{
		return *this = convert<T>() * other;
	}

	template <Impl::IsValueOperand T>
	Var& operator *= (const T& other) = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var& operator *= (const T& other) = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	Var& operator /= (const Var& other);
		/// Assigns *this / other to this Var. If it throws, this Var is unchanged.

	template <Impl::IsVarLeftOperand T>
	Var& operator /= (const T& other)
		/// Assigns *this / Var(other) to this Var, where other drives.
	{
		return assignResult(Impl::Operation::DIVIDE, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasDivision<T>
	Var& operator /= (const T& other)
		/// Assigns convert<T>() / other, the operation of T, to this Var.
	{
		return *this = convert<T>() / other;
	}

	template <Impl::IsValueOperand T>
	Var& operator /= (const T& other) = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var& operator /= (const T& other) = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	Var& operator %= (const Var& other);
		/// Assigns *this % other to this Var. If it throws, this Var is unchanged.

	template <Impl::IsVarLeftOperand T>
	Var& operator %= (const T& other)
		/// Assigns *this % Var(other) to this Var, where other drives.
	{
		return assignResult(Impl::Operation::MODULO, Impl::operandOf(other), Driving::RIGHT);
	}

	template <Impl::IsValueOperand T>
		requires Impl::ConvertsFromVar<T> && Impl::HasModulo<T>
	Var& operator %= (const T& other)
		/// Assigns convert<T>() % other, the operation of T, to this Var.
	{
		return *this = convert<T>() % other;
	}

	template <Impl::IsValueOperand T>
	Var& operator %= (const T& other) = delete;
		/// A value of a type that a Var does not convert to, or without this operation in C++, is
		/// not an operand.

	template <Impl::IsScopedEnum T>
	Var& operator %= (const T& other) = delete;
		/// A scoped enumeration is not an arithmetic operand, as in C++.

	Var& operator ++ ();
		/// Assigns *this + 1 to this Var (see the class documentation). If it throws, this Var is unchanged.

	Var operator ++ (int);
		/// Assigns *this + 1 to this Var and returns the previous value.

	Var& operator -- ();
		/// Assigns *this - 1 to this Var (see the class documentation). If it throws, this Var is unchanged.

	Var operator -- (int);
		/// Assigns *this - 1 to this Var and returns the previous value.

	[[nodiscard]] bool operator == (const Var& other) const;
		/// Returns std::is_eq(*this <=> other). Operator != is rewritten from it.

	template <Impl::IsVarOperand T>
	[[nodiscard]] bool operator == (const T& other) const
		/// Returns *this == Var(other), where other drives (see the class documentation);
		/// also used for other == *this.
	{
		// Values of the same type compare as that type, so the Var need not be built.
		if constexpr (std::is_floating_point_v<T>)
		{
			if (const VarHolderImpl<T>* pHolder = holderOf<T>(); pHolder != nullptr)
				return std::is_eq(Impl::compareFloatingPoint(pHolder->value(), other));
		}
		else if constexpr (std::is_arithmetic_v<T>)
		{
			if (const VarHolderImpl<T>* pHolder = holderOf<T>(); pHolder != nullptr)
				return pHolder->value() == other;
		}
		else if constexpr (Impl::IsStringOperand<T>)
		{
			if (const VarHolderImpl<std::string>* pHolder = holderOf<std::string>(); pHolder != nullptr)
				return pHolder->value() == viewOf(other);
		}
		return equalsOperand(other);
	}

	[[nodiscard]] std::weak_ordering operator <=> (const Var& other) const;
		/// Compares this value with other in the strict weak order of two Vars (see the class
		/// documentation). Operators <, <=, > and >= are rewritten from it.
		///
		/// Throws a BadCastException if two values of the same type that compare by their
		/// string conversion do not convert to a string.

	template <Impl::IsVarOperand T>
	[[nodiscard]] std::partial_ordering operator <=> (const T& other) const
		/// Returns *this <=> Var(other), where other drives (see the class documentation);
		/// also used for other <=> *this.
	{
		// A plain char comparison is signed on some platforms; the slow path compares unsigned bytes.
		if constexpr (std::is_floating_point_v<T>)
		{
			if (const VarHolderImpl<T>* pHolder = holderOf<T>(); pHolder != nullptr)
				return Impl::compareFloatingPoint(pHolder->value(), other);
		}
		else if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, char>)
		{
			if (const VarHolderImpl<T>* pHolder = holderOf<T>(); pHolder != nullptr)
				return pHolder->value() <=> other;
		}
		else if constexpr (Impl::IsStringOperand<T>)
		{
			if (const VarHolderImpl<std::string>* pHolder = holderOf<std::string>(); pHolder != nullptr)
				return std::string_view(pHolder->value()) <=> viewOf(other);
		}
		return compareOperand(other);
	}

	[[nodiscard]] bool isArray() const;
		/// Returns true if Var is an array.

	[[nodiscard]] bool isVector() const;
		/// Returns true if Var represents a vector.

	[[nodiscard]] bool isList() const;
		/// Returns true if Var represents a list.

	[[nodiscard]] bool isDeque() const;
		/// Returns true if Var represents a deque.

	[[nodiscard]] bool isStruct() const;
		/// Returns true if Var represents a struct.

	[[nodiscard]] bool isOrdered() const;
		/// Returns true if Var represents an ordered struct,
		/// false if struct is sorted.

	[[nodiscard]] char& at(std::size_t n);
		/// Returns character at position n. This function only works with
		/// Var containing a std::string.


	template <Impl::IsVarIndex T>
	[[nodiscard]] Var& operator [] (const T& n)
		/// Returns the element at the index n of an array or the member with the key n
		/// of a struct, which is inserted if it is missing; n is an integer other than
		/// bool and a character, or a name (const char*, std::string_view) of a struct
		/// with string keys.
		///
		/// Throws InvalidAccessException if the Var is empty or not such a container,
		/// RangeException if an index is out of the range of an array or the key
		/// type of a struct.
	{
		if constexpr (Impl::IsIntegerIndex<T>) return getAt(Impl::indexOf(n));
		else return getAt(n);
	}

	template <Impl::IsVarIndex T>
	[[nodiscard]] const Var& operator [] (const T& n) const
		/// Returns the element at the index n of an array or the member with the key n
		/// of a struct, which is not inserted if it is missing.
		///
		/// Throws InvalidAccessException if the Var is empty or not such a container,
		/// RangeException if an index is out of the range of an array or the key
		/// type of a struct, NotFoundException if the struct has no such member.
	{
		if constexpr (Impl::IsIntegerIndex<T>) return getAt(Impl::indexOf(n));
		else return getAt(n);
	}

	template <Impl::IsRejectedVarIndex T>
	Var& operator [] (const T& n) = delete;
		/// A floating-point number, a bool or a character is not an index, also not
		/// through the conversion to the Var key of operator [] (const Var&).

	template <Impl::IsRejectedVarIndex T>
	const Var& operator [] (const T& n) const = delete;
		/// A floating-point number, a bool or a character is not an index, also not
		/// through the conversion to the Var key of operator [] (const Var&).

	[[nodiscard]] Var& operator [] (const std::string& name);
		/// Returns the member with the given name of a struct, which is inserted
		/// if it is missing.
		///
		/// Throws InvalidAccessException if the Var is empty or not a struct with string keys.

	[[nodiscard]] const Var& operator [] (const std::string& name) const;
		/// Returns the member with the given name of a struct.
		///
		/// Throws InvalidAccessException if the Var is empty or not a struct with string keys,
		/// NotFoundException if the struct has no such member.

	[[nodiscard]] Var& operator [] (const Var& key);
		/// Returns the element or member as operator [] does for the value of key:
		/// an integer is an index, a string a name.
		///
		/// Throws InvalidArgumentException if key holds neither an integer nor a string.

	[[nodiscard]] const Var& operator [] (const Var& key) const;
		/// Returns the element or member as operator [] does for the value of key:
		/// an integer is an index, a string a name.
		///
		/// Throws InvalidArgumentException if key holds neither an integer nor a string.

	[[nodiscard]] const std::type_info& type() const noexcept;
		/// Returns the type information of the stored content.

	[[nodiscard]] std::string typeName(bool demangle = true) const;
		/// Returns the type name of the stored content.
		/// If demangling is available and emangle is true,
		/// the returnsed string will be demangled.

	void clear() noexcept;
		/// Empties Var.

	[[nodiscard]] bool isEmpty() const noexcept;
		/// Returns true if empty.

	[[nodiscard]] bool isLocal() const noexcept;
		/// Returns true if the content is stored locally. Always false with POCO_NO_SOO.

	[[nodiscard]] bool isInteger() const;
		/// Returns true if stored value is integer.

	[[nodiscard]] bool isSigned() const;
		/// Returns true if stored value is signed.

	[[nodiscard]] bool isNumeric() const;
		/// Returns true if stored value is numeric.
		/// Returns false for numeric strings (e.g. "123" is string, not number)

	[[nodiscard]] bool isBoolean() const;
		/// Returns true if stored value is boolean.
		/// Returns false for boolean strings (e.g. "true" is string, not number)

	[[nodiscard]] bool isString() const;
		/// Returns true if stored value is std::string.

	[[nodiscard]] bool isDate() const;
		/// Returns true if stored value represents a date.

	[[nodiscard]] bool isTime() const;
		/// Returns true if stored value represents time or date/time.

	[[nodiscard]] bool isDateTime() const;
		/// Returns true if stored value represents a date/time.

	[[nodiscard]] bool isUUID() const;
		/// Returns true if stored value is a Poco::UUID.

	[[nodiscard]] std::size_t size() const;
		/// Returns the size of this Var.
		/// This function returns 0 when Var is empty, 1 for POD or the size (i.e. length)
		/// for held container.

	[[nodiscard]] std::string toString() const;
		/// Returns the stored value as string.

	void appendJSON(std::string& json) const;
		/// Appends the value in JSON format, as toString(const Var&) returns it, to json.

	[[nodiscard]] static Var parse(std::string_view json);
		/// Parses a JSON text (RFC 8259) and returns its value: an object as a
		/// DynamicStruct, an array as a std::vector<Var>, a string as a std::string,
		/// true and false as bool and null as an empty Var. An integer is an Int64,
		/// outside the range of Int64 a UInt64; a number with a fraction or an exponent
		/// is a double. Beyond RFC 8259, a number may have a + sign, leading zeros and no
		/// digit before or after the decimal point ("+5", "03", ".5", "5.").
		///
		/// Throws a DataFormatException if json is not a JSON text, if objects and arrays
		/// are nested deeper than 128 levels, for an integer outside the ranges of Int64
		/// and UInt64, and for a number outside the range of double.

	[[nodiscard]] static std::string toString(const Var& var);
		/// Converts the Var to a string in JSON format, which differs from convert<std::string>()
		/// and toString(). NaN and infinity are written as null, a negative zero as 0. A long double
		/// wider than double keeps its digits where the standard library formats it; elsewhere it is
		/// converted through double and throws a RangeException outside its range.

private:
	[[nodiscard]] Var& getAt(std::size_t n);
	[[nodiscard]] const Var& getAt(std::size_t n) const;
	[[nodiscard]] Var& getAt(std::string_view name);
	[[nodiscard]] const Var& getAt(std::string_view name) const;

	enum class Driving: unsigned char
		/// The driving operand of an operator (see the class documentation).
	{
		LEFT,
		RIGHT
	};

	[[nodiscard]] static Var calculate(const Var& left, Impl::Operation operation, const Var& right,
		Driving driving = Driving::LEFT);
		/// Implements the arithmetic operators; '+' concatenates if the driving operand holds a string.

	[[nodiscard]] static Var calculateWithConversion(const Var& left, Impl::Operation operation, const Var& right,
		Driving driving);
		/// Implements calculate() for operands that are not both numbers or bools with a type id.

	Var& assignResult(Impl::Operation operation, const Var& other, Driving driving = Driving::LEFT);
		/// Implements the compound assignment operators.

	[[nodiscard]] bool equalsWithKeys(const Var& other) const;
		/// Implements operator == for operands other than two numbers of the same type.

	[[nodiscard]] std::weak_ordering orderWithKeys(const Var& other) const;
		/// Implements operator <=> for operands other than two numbers of the same type.

	[[nodiscard]] static std::partial_ordering compare(const Var& left, const Var& right, Driving driving);
		/// Implements the comparison with a value that is not a Var: returns the order of left relative to right.

	template <typename T>
	[[nodiscard]] bool equalsOperand(const T& other) const
		/// Returns *this == Impl::operandOf(other), where other drives. Apart from operator == (const T&),
		/// so that its fast path has no cleanup of a temporary Var and is inlined.
	{
		return std::is_eq(compare(*this, Impl::operandOf(other), Driving::RIGHT));
	}

	template <typename T>
	[[nodiscard]] std::partial_ordering compareOperand(const T& other) const
		/// Returns *this <=> Impl::operandOf(other), where other drives, apart from operator <=> (const T&)
		/// as equalsOperand().
	{
		return compare(*this, Impl::operandOf(other), Driving::RIGHT);
	}

	template <typename T, typename E>
	[[nodiscard]] VarHolderImpl<T>* holderImpl(const std::string& errorMessage = "") const;

	[[noreturn]] static void throwEmptyConversion();
		/// Throws the InvalidAccessException of a conversion of an empty Var.

	[[noreturn]] static void throwEmptyAccess();
		/// Throws the InvalidAccessException of an access to the elements of an empty Var.

	[[nodiscard]] static std::string copyOf(const char* pVal);
		/// Returns a std::string copy of the null-terminated string pVal.
		/// Throws an InvalidArgumentException if pVal is null.

	template <typename T>
	[[nodiscard]] static std::string_view viewOf(const T& value)
		/// Returns the string operand value as a std::string_view.
		/// Throws an InvalidArgumentException if value is a null pointer, as copyOf() does.
	{
		if constexpr (std::is_pointer_v<T>)
		{
			if (value == nullptr) throwNullPointer();
		}
		return std::string_view(value);
	}

	[[noreturn]] static void throwNullPointer();
		/// Throws the InvalidArgumentException for a null character pointer.

	[[noreturn]] static void throwExtractError(const VarHolder* pHolder, const std::type_info& to);
		/// Throws the exception of extract() for a Var whose holder pHolder does not hold a value
		/// of type to: an InvalidAccessException if pHolder is null, otherwise a BadCastException.

	template <typename T>
	[[nodiscard]] VarHolderImpl<T>* holderOf() const
		/// Returns the content if it holds a T, otherwise nullptr.
		/// A holder with a type id is recognized by the id in the
		/// placeholder, any other holder by its type().
	{
		constexpr unsigned char expected = Placeholder<VarHolder>::holderTypeId<VarHolderImpl<T>, T>();
		const unsigned char typeId = _placeholder.typeId();
		if constexpr (expected != Poco::Impl::TYPE_ID_OTHER)
		{
			if (typeId == expected) return static_cast<VarHolderImpl<T>*>(content());
		}
		// A holder with a type id is the VarHolderImpl of the type of its id;
		// a holder derived from VarHolderImpl<T> has no type id.
		if (typeId != Poco::Impl::TYPE_ID_OTHER) return nullptr;
		// A holder without a type id may return typeid(T) from type() without being a VarHolderImpl<T>.
		return static_cast<VarHolderImpl<T>*>(contentOfType(typeid(T), &holderImplOf<T>));
	}

	using HolderCast = VarHolder* (*)(VarHolder* pHolder);
		/// A function that returns pHolder if it is of a certain class, otherwise nullptr.

	template <typename T>
	[[nodiscard]] static VarHolder* holderImplOf(VarHolder* pHolder)
		/// Returns pHolder if it is a VarHolderImpl<T>, otherwise nullptr.
	{
		return dynamic_cast<VarHolderImpl<T>*>(pHolder);
	}

	[[nodiscard]] VarHolder* contentOfType(const std::type_info& type, HolderCast holderCast) const;
		/// Returns the content if its type() is type and holderCast returns it, otherwise nullptr.
		/// It is not inline, so that the inline fast path of holderOf() stays small.

	[[nodiscard]] bool holdsAddress(const void* pAddress) const;
		/// Returns true if pAddress is the address of this Var or of anything
		/// it holds (see VarHolder::holdsAddress()), and for any address if the
		/// content is held by a holder without a type id.

	template <typename K, typename M, typename S>
	[[nodiscard]] static bool containerHoldsAddress(const Struct<K, M, S>& container, const void* pAddress)
		/// Returns true if a member of container holds pAddress (see holdsAddress()).
	{
		return std::ranges::any_of(container, [pAddress](const auto& member) { return member.second.holdsAddress(pAddress); });
	}

	template <typename C>
	[[nodiscard]] static bool containerHoldsAddress(const C& container, const void* pAddress)
		/// Returns true if an element of container, a sequence of Var, holds pAddress (see holdsAddress()).
	{
		return std::ranges::any_of(container, [pAddress](const Var& element) { return element.holdsAddress(pAddress); });
	}

	[[nodiscard]] VarHolder* content() const
	{
		return _placeholder.content();
	}

	template<typename ValueType>
	void construct(const ValueType& value)
	{
		_placeholder.create<VarHolderImpl<ValueType>, ValueType>(value);
	}

	void construct(const Var& other);

	template <typename T>
	void moveIn(T&& value)
		/// Constructs the content of an empty Var from the rvalue value,
		/// which is moved if T is move constructible and copied otherwise.
	{
		static_assert(!std::is_reference_v<T>, "moveIn() requires an rvalue");
		// Not part of IsMovableIntoVar: there, the check recurses for types
		// that convert to Var, such as Poco::Tuple<Var, ...>.
		if constexpr (std::is_move_constructible_v<T>)
			_placeholder.create<VarHolderImpl<T>, T>(std::forward<T>(value));
		else
			construct(std::as_const(value));
	}

	template <typename T>
	void replace(T&& value)
		/// Replaces the content with value. The new content is built before
		/// the old one is destroyed, because value may refer to the old content,
		/// unless a container of the same type is assigned in place (see Var).
	{
		using ValueType = std::remove_cvref_t<T>;
		// Nothing can throw after the old content is destroyed: the value is already taken out,
		// and a locally stored holder is built from it without an exception.
		if constexpr (std::is_nothrow_constructible_v<ValueType, T&&> && std::is_nothrow_constructible_v<VarHolderImpl<ValueType>, ValueType&&> &&
			Placeholder<VarHolder>::storesLocally<VarHolderImpl<ValueType>, ValueType>())
		{
			ValueType copy(std::forward<T>(value));
			clear();
			moveIn(std::move(copy));
		}
		else
		{
			constexpr unsigned char typeId = Placeholder<VarHolder>::holderTypeId<VarHolderImpl<ValueType>, ValueType>();
			// Only POCO's own holder is assigned in place; a holder derived from it has no type id.
			if constexpr (Impl::IS_VAR_CONTAINER<ValueType> && std::is_lvalue_reference_v<T> && typeId != Poco::Impl::TYPE_ID_OTHER)
			{
				if (_placeholder.typeId() == typeId && !holdsAddress(&value) && !containerHoldsAddress(value, this))
				{
					if constexpr (Impl::IS_VAR_SEQUENCE<ValueType>)
						Impl::assignSequence(extract<ValueType>(), value);
					else
						extract<ValueType>() = value;
					return;
				}
			}
			Var tmp(std::forward<T>(value));
			_placeholder.moveFrom(tmp._placeholder);
		}
	}

	Placeholder<VarHolder> _placeholder;

	friend class Impl::VarPosition;

	friend class VarHolder;
};


static_assert(std::is_nothrow_move_constructible_v<Var>, "the move constructor of Var must not throw");
static_assert(std::is_nothrow_move_assignable_v<Var>, "the move assignment of Var must not throw");


///
/// inlines
///


///
/// Var members
///

// Defaulted outside the class, so that value-initialization does not zero the storage first.
inline Var::Var() = default;


// The string constructors delegate to Var(T&&), so that the placeholder needs no cleanup if the copy
// of the string throws.
inline Var::Var(const char* pVal):
	Var(copyOf(pVal))
{
}


inline Var::Var(std::string_view val):
	Var(std::string(val))
{
}


inline std::string Var::copyOf(const char* pVal)
{
	if (pVal == nullptr) throwNullPointer();
	return std::string(pVal);
}


inline void Var::construct(const Var& other)
{
	if (!other.isEmpty())
		static_cast<void>(other.content()->clone(&_placeholder));
}


inline void Var::swap(Var& other) noexcept
{
	_placeholder.swap(other._placeholder);
}



inline const std::type_info& Var::type() const noexcept
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->type() : typeid(void);
}


inline Var::ConstIterator Var::begin() const
{
	return {this, false};
}


inline Var::ConstIterator Var::end() const
{
	return {this, true};
}


inline Var::Iterator Var::begin()
{
	return {this, false};
}


inline Var::Iterator Var::end()
{
	return {this, true};
}


inline Var& Var::getAt(std::size_t n)
{
	VarHolder* pHolder = content();
	if (pHolder == nullptr) throwEmptyAccess();
	return pHolder->at(n);
}


inline const Var& Var::getAt(std::size_t n) const
{
	const VarHolder* pHolder = content();
	if (pHolder == nullptr) throwEmptyAccess();
	return pHolder->at(n);
}


inline Var& Var::getAt(std::string_view name)
{
	VarHolder* pHolder = content();
	if (pHolder == nullptr) throwEmptyAccess();
	return pHolder->at(name);
}


inline const Var& Var::getAt(std::string_view name) const
{
	const VarHolder* pHolder = content();
	if (pHolder == nullptr) throwEmptyAccess();
	return pHolder->at(name);
}


inline Var& Var::operator [] (const std::string& name)
{
	return getAt(std::string_view(name));
}


inline const Var& Var::operator [] (const std::string& name) const
{
	return getAt(std::string_view(name));
}


inline Var Var::operator + (const Var& other) const
{
	return calculate(*this, Impl::Operation::ADD, other);
}


inline Var Var::operator - (const Var& other) const
{
	return calculate(*this, Impl::Operation::SUBTRACT, other);
}


inline Var Var::operator * (const Var& other) const
{
	return calculate(*this, Impl::Operation::MULTIPLY, other);
}


inline Var Var::operator / (const Var& other) const
{
	return calculate(*this, Impl::Operation::DIVIDE, other);
}


inline Var Var::operator % (const Var& other) const
{
	return calculate(*this, Impl::Operation::MODULO, other);
}


inline Var& Var::operator += (const Var& other)
{
	return assignResult(Impl::Operation::ADD, other);
}


inline Var& Var::operator -= (const Var& other)
{
	return assignResult(Impl::Operation::SUBTRACT, other);
}


inline Var& Var::operator *= (const Var& other)
{
	return assignResult(Impl::Operation::MULTIPLY, other);
}


inline Var& Var::operator /= (const Var& other)
{
	return assignResult(Impl::Operation::DIVIDE, other);
}


inline Var& Var::operator %= (const Var& other)
{
	return assignResult(Impl::Operation::MODULO, other);
}


inline bool Var::operator ! () const
{
	return !convert<bool>();
}


inline bool Var::isEmpty() const noexcept
{
	return nullptr == content();
}


inline bool Var::isLocal() const noexcept
{
	return _placeholder.isLocal();
}


inline bool Var::holdsAddress(const void* pAddress) const
{
	if (this == pAddress) return true;
	if (_placeholder.holdsLeaf()) return false;
	// Only POCO's own holders have a type id; a holder derived from one may keep its value elsewhere.
	return _placeholder.typeId() == Poco::Impl::TYPE_ID_OTHER || content()->holdsAddress(pAddress);
}


inline void Var::clear() noexcept
{
	_placeholder.erase();
}


inline bool Var::isArray() const
{
	if (isEmpty() || isString()) return false;

	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isArray() : false;
}


inline bool Var::isVector() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isVector() : false;
}


inline bool Var::isList() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isList() : false;
}


inline bool Var::isDeque() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isDeque() : false;
}


inline bool Var::isStruct() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isStruct() : false;
}


inline bool Var::isOrdered() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isOrdered() : false;
}


inline bool Var::isInteger() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isInteger() : false;
}


inline bool Var::isSigned() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isSigned() : false;
}


inline bool Var::isNumeric() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isNumeric() : false;
}


inline bool Var::isBoolean() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isBoolean() : false;
}


inline bool Var::isString() const
{
	// The type id identifies the POCO holders without a virtual call; the others are asked.
	const unsigned char typeId = _placeholder.typeId();
	if (typeId != Poco::Impl::TYPE_ID_OTHER)
	{
		return typeId == VarHolder::holderTypeId<VarHolderImpl<std::string>, std::string>() ||
			typeId == VarHolder::holderTypeId<VarHolderImpl<UTF16String>, UTF16String>();
	}
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isString() : false;
}


inline bool Var::isDate() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isDate() : false;
}


inline bool Var::isTime() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isTime() : false;
}


inline bool Var::isDateTime() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isDateTime() : false;
}


inline bool Var::isUUID() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->isUUID() : false;
}


inline std::size_t Var::size() const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr) ? pHolder->size() : 0;
}


inline void Var::appendJSON(std::string& json) const
{
	const VarHolder* pHolder = content();
	if (pHolder == nullptr)
		json.append("null");
	else
		pHolder->appendJSON(json);
}


///
/// VarHolder members that need the definition of Var
///

template <typename C>
bool VarHolder::containerHoldsAddress(const C& container, const void* pAddress)
{
	return Var::containerHoldsAddress(container, pAddress);
}


///
/// Var non-member functions
///

template <typename T>
inline Var Impl::operandOf(const T& value)
{
	// A character pointer goes through Var(const char*), which rejects a null pointer.
	if constexpr (Impl::IsStringOperand<T> && !std::same_as<T, std::string> && !Impl::IsStoredAsString<T>)
		return Var(std::string(std::string_view(value)));
	else
		return Var(value);
}


inline void swap(Var& var1, Var& var2) noexcept
	/// Swaps the content of the two Vars.
{
	var1.swap(var2);
}


template <Impl::IsVarLeftOperand T>
[[nodiscard]] inline Var operator + (const T& left, const Var& right)
	/// Returns Var(left) + right.
{
	return Impl::operandOf(left) + right;
}


template <Impl::IsScopedEnum T>
Var operator + (const T& left, const Var& right) = delete;
	/// A scoped enumeration is not an arithmetic operand, as in C++.


template <Impl::IsVarLeftOperand T>
[[nodiscard]] inline Var operator - (const T& left, const Var& right)
	/// Returns Var(left) - right.
{
	return Impl::operandOf(left) - right;
}


template <Impl::IsScopedEnum T>
Var operator - (const T& left, const Var& right) = delete;
	/// A scoped enumeration is not an arithmetic operand, as in C++.


template <Impl::IsVarLeftOperand T>
[[nodiscard]] inline Var operator * (const T& left, const Var& right)
	/// Returns Var(left) * right.
{
	return Impl::operandOf(left) * right;
}


template <Impl::IsScopedEnum T>
Var operator * (const T& left, const Var& right) = delete;
	/// A scoped enumeration is not an arithmetic operand, as in C++.


template <Impl::IsVarLeftOperand T>
[[nodiscard]] inline Var operator / (const T& left, const Var& right)
	/// Returns Var(left) / right.
{
	return Impl::operandOf(left) / right;
}


template <Impl::IsScopedEnum T>
Var operator / (const T& left, const Var& right) = delete;
	/// A scoped enumeration is not an arithmetic operand, as in C++.


template <Impl::IsVarLeftOperand T>
[[nodiscard]] inline Var operator % (const T& left, const Var& right)
	/// Returns Var(left) % right.
{
	return Impl::operandOf(left) % right;
}


template <Impl::IsScopedEnum T>
Var operator % (const T& left, const Var& right) = delete;
	/// A scoped enumeration is not an arithmetic operand, as in C++.


template <Impl::IsVarAssignmentTarget T>
inline T& operator += (T& left, const Var& right)
	/// Assigns Var(left) + right, converted to T, to left.
{
	left = (Var(left) + right).convert<T>();
	return left;
}


template <Impl::IsVarAssignmentTarget T>
inline T& operator -= (T& left, const Var& right)
	/// Assigns Var(left) - right, converted to T, to left.
{
	left = (Var(left) - right).convert<T>();
	return left;
}


template <Impl::IsVarAssignmentTarget T>
inline T& operator *= (T& left, const Var& right)
	/// Assigns Var(left) * right, converted to T, to left.
{
	left = (Var(left) * right).convert<T>();
	return left;
}


template <Impl::IsVarAssignmentTarget T>
inline T& operator /= (T& left, const Var& right)
	/// Assigns Var(left) / right, converted to T, to left.
{
	left = (Var(left) / right).convert<T>();
	return left;
}


template <Impl::IsVarAssignmentTarget T>
inline T& operator %= (T& left, const Var& right)
	/// Assigns Var(left) % right, converted to T, to left.
{
	left = (Var(left) % right).convert<T>();
	return left;
}


} // namespace Poco::Dynamic


#include "Poco/Dynamic/VarInstantiations.h"


#endif // Foundation_Var_INCLUDED
