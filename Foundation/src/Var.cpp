//
// Var.cpp
//
// Library: Foundation
// Package: Core
// Module:  Var
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/VarHolder.h"
#include "Poco/Ascii.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/NumberParser.h"
#include "Poco/NumericString.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/UTFString.h"
#include "Poco/UUID.h"
#include "Poco/ValueTypeId.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <typeinfo>
#include <variant>
#include <vector>
#include <utility>


namespace Poco::Dynamic {


namespace {


enum class Kind: unsigned char
	/// The kinds of values, in the order of two Vars.
{
	EMPTY,
	BOOLEAN,
	NUMBER,
	STRING,
	TIME,
	OTHER
};


template <typename T>
constexpr unsigned char TYPE_ID = VarHolder::holderTypeId<VarHolderImpl<T>, T>();
	/// The type id of the holder of T, or TYPE_ID_OTHER.


using Number = std::variant<Int64, UInt64, double, long double>;
	/// A number as the operators compute with it: a signed or an unsigned
	/// integer, double for float and double, or long double.


template <typename T>
[[nodiscard]] const T& valueOf(const VarHolder* pHolder)
{
	return static_cast<const VarHolderImpl<T>*>(pHolder)->value();
}


template <typename T>
[[nodiscard]] T convertedValueOf(const VarHolder* pHolder)
{
	T value{};
	pHolder->convert(value);
	return value;
}


[[nodiscard]] bool holdsString(unsigned char typeId)
	/// Returns true if typeId is the type id of std::string. Without type ids, it is always false.
{
	return typeId == TYPE_ID<std::string>;
}


template <typename T>
[[nodiscard]] Number toNumber(T value)
{
	if constexpr (std::is_same_v<T, long double>)
		return value;
	else if constexpr (std::is_floating_point_v<T>)
		return static_cast<double>(value);
	else if constexpr (Impl::isSignedType<T>())
		return static_cast<Int64>(value);
	else
		return Impl::convertNumber<UInt64>(value);
}


template <typename T, typename... Ts>
[[nodiscard]] std::optional<Number> numberWithTypeId(const VarHolder* pHolder, unsigned char typeId)
	/// Returns the number held if typeId is the type id of T or of one of Ts, otherwise no value.
{
	if (typeId == TYPE_ID<T>) return toNumber(valueOf<T>(pHolder));
	if constexpr (sizeof...(Ts) > 0)
		return numberWithTypeId<Ts...>(pHolder, typeId);
	else
		return std::nullopt;
}


template <typename T, typename... Ts>
[[nodiscard]] unsigned char typeIdOfHolder(const VarHolder& holder, const std::type_info& type)
	/// Returns the type id of T or of one of Ts if holder, whose type() is type, is its VarHolderImpl,
	/// otherwise TYPE_ID_OTHER.
{
	if (type == typeid(T))
		return (dynamic_cast<const VarHolderImpl<T>*>(&holder) != nullptr) ? TYPE_ID<T> : Poco::Impl::TYPE_ID_OTHER;
	if constexpr (sizeof...(Ts) > 0)
		return typeIdOfHolder<Ts...>(holder, type);
	else
		return Poco::Impl::TYPE_ID_OTHER;
}


[[nodiscard]] Kind kindOf(const VarHolder* pHolder)
{
	if (pHolder == nullptr) return Kind::EMPTY;
	if (pHolder->isBoolean()) return Kind::BOOLEAN;
	if (pHolder->isNumeric()) return Kind::NUMBER;
	if (pHolder->isString()) return Kind::STRING;
	if (pHolder->isDate() || pHolder->isTime()) return Kind::TIME;
	return Kind::OTHER;
}


[[nodiscard]] const char* symbolOf(Impl::Operation operation)
{
	switch (operation)
	{
	case Impl::Operation::ADD:
		return "+";
	case Impl::Operation::SUBTRACT:
		return "-";
	case Impl::Operation::MULTIPLY:
		return "*";
	case Impl::Operation::DIVIDE:
		return "/";
	case Impl::Operation::MODULO:
		return "%";
	default:
		poco_bugcheck();
	}
}


[[nodiscard]] std::string textOf(const Number& number)
{
	std::string text;
	std::visit([&text](auto value) { Impl::appendNumber(text, value); }, number);
	return text;
}


[[nodiscard]] std::pair<bool, UInt64> signAndMagnitudeOf(const Number& integer)
	/// Returns whether the integer, an Int64 or a UInt64, is negative, and its absolute value.
{
	if (const Int64* pSigned = std::get_if<Int64>(&integer); pSigned != nullptr)
	{
		const auto magnitude = static_cast<UInt64>(*pSigned);
		return (*pSigned < 0) ? std::pair(true, UInt64(0) - magnitude) : std::pair(false, magnitude);
	}
	return {false, std::get<UInt64>(integer)};
}


[[nodiscard]] std::pair<bool, UInt64> calculateIntegers(const Number& left, Impl::Operation operation, const Number& right)
	/// Returns the exact result of the operation on two integers, each an Int64 or a UInt64, as its sign
	/// and absolute value. Throws a RangeException if it is outside the ranges of Int64 and UInt64, an
	/// InvalidArgumentException for a division or a modulo by zero.
{
	constexpr UInt64 MAX_NEGATIVE_MAGNITUDE = UInt64(1) << 63;

	const auto [leftNegative, leftMagnitude] = signAndMagnitudeOf(left);
	const auto [rightNegative, rightMagnitude] = signAndMagnitudeOf(right);
	// A subtraction adds the negated right operand.
	const bool addendNegative = (operation == Impl::Operation::SUBTRACT) != rightNegative;
	bool negative = false;
	UInt64 magnitude = 0;
	bool fits = true;
	switch (operation)
	{
	case Impl::Operation::ADD:
	case Impl::Operation::SUBTRACT:
		if (leftNegative == addendNegative)
		{
			negative = leftNegative;
			magnitude = leftMagnitude + rightMagnitude;
			fits = magnitude >= leftMagnitude;
		}
		else
		{
			negative = (leftMagnitude >= rightMagnitude) ? leftNegative : addendNegative;
			magnitude = (leftMagnitude >= rightMagnitude) ? leftMagnitude - rightMagnitude : rightMagnitude - leftMagnitude;
		}
		break;
	case Impl::Operation::MULTIPLY:
		negative = leftNegative != rightNegative;
		fits = Poco::safeMultiply(magnitude, leftMagnitude, rightMagnitude);
		break;
	case Impl::Operation::DIVIDE:
		if (rightMagnitude == 0) throw InvalidArgumentException("Integer division by zero");
		negative = leftNegative != rightNegative;
		magnitude = leftMagnitude / rightMagnitude;
		break;
	case Impl::Operation::MODULO:
		if (rightMagnitude == 0) throw InvalidArgumentException("Integer modulo by zero");
		negative = leftNegative;
		magnitude = leftMagnitude % rightMagnitude;
		break;
	default:
		poco_bugcheck();
	}
	if (!fits || (negative && magnitude > MAX_NEGATIVE_MAGNITUDE))
	{
		throw RangeException(Poco::format("%s %s %s is outside the ranges of Int64 and UInt64",
			textOf(left), std::string(symbolOf(operation)), textOf(right)));
	}
	return {negative && magnitude != 0, magnitude};
}


[[nodiscard]] std::optional<Int64> checkedInt64Result(const Number& left, Impl::Operation operation, const Number& right)
	/// Returns the result of an addition, a subtraction or a multiplication of two Int64 values if Int64
	/// holds it, otherwise no value; calculateIntegers() computes the other cases.
{
	constexpr Int64 MIN = std::numeric_limits<Int64>::min();
	constexpr Int64 MAX = std::numeric_limits<Int64>::max();

	const Int64* pLeft = std::get_if<Int64>(&left);
	const Int64* pRight = std::get_if<Int64>(&right);
	if (pLeft == nullptr || pRight == nullptr) return std::nullopt;
	const Int64 a = *pLeft;
	const Int64 b = *pRight;
	switch (operation)
	{
	case Impl::Operation::ADD:
		if ((b >= 0) ? a <= MAX - b : a >= MIN - b) return a + b;
		return std::nullopt;
	case Impl::Operation::SUBTRACT:
		if ((b >= 0) ? a >= MIN + b : a <= MAX + b) return a - b;
		return std::nullopt;
	case Impl::Operation::MULTIPLY:
		if (Int64 product = 0; Poco::safeMultiply(product, a, b)) return product;
		return std::nullopt;
	default:
		return std::nullopt;
	}
}


template <typename R, typename V>
[[nodiscard]] Var integerResultOf(V value)
	/// Returns value as R if R holds it, otherwise as the 64-bit type of the signedness of R if
	/// that holds it, otherwise as the other 64-bit type.
{
	using SameSignedness = std::conditional_t<std::is_signed_v<R>, Int64, UInt64>;
	using OtherSignedness = std::conditional_t<std::is_signed_v<R>, UInt64, Int64>;
	if (std::in_range<R>(value)) return static_cast<R>(value);
	if (std::in_range<SameSignedness>(value)) return static_cast<SameSignedness>(value);
	return static_cast<OtherSignedness>(value);
}


template <typename R>
[[nodiscard]] Var integerResult(bool negative, UInt64 magnitude)
	/// Returns the integer with the given sign and absolute value as integerResultOf() does.
{
	// Negating magnitude - 1 cannot overflow at the minimum of Int64.
	if (negative) return integerResultOf<R>(-static_cast<Int64>(magnitude - 1) - 1);
	return integerResultOf<R>(magnitude);
}


template <typename T>
[[nodiscard]] T calculateFloatingPoint(T left, Impl::Operation operation, T right)
{
	switch (operation)
	{
	case Impl::Operation::ADD:
		return left + right;
	case Impl::Operation::SUBTRACT:
		return left - right;
	case Impl::Operation::MULTIPLY:
		return left * right;
	case Impl::Operation::DIVIDE:
		return left / right;
	case Impl::Operation::MODULO:
		return std::fmod(left, right);
	default:
		poco_bugcheck();
	}
}


template <typename R>
[[nodiscard]] R floatingPointOf(const Number& number)
	/// Returns number converted to the floating-point type R, as C++ converts it.
{
	if (const auto* pValue = std::get_if<Int64>(&number); pValue != nullptr) return static_cast<R>(*pValue);
	if (const auto* pValue = std::get_if<UInt64>(&number); pValue != nullptr) return static_cast<R>(*pValue);
	if (const auto* pValue = std::get_if<double>(&number); pValue != nullptr) return static_cast<R>(*pValue);
	return static_cast<R>(std::get<long double>(number));
}


template <typename R>
[[nodiscard]] Var calculateIn(const Number& left, Impl::Operation operation, const Number& right)
	/// Returns the result of the operation, where R is the type that C++ gives the result for the
	/// types of the operands.
{
	static_assert(std::is_floating_point_v<R> || (std::is_integral_v<R> && !std::is_same_v<R, bool>),
		"calculateIn() computes in a floating-point type or in an integral type other than bool");
	if constexpr (std::is_floating_point_v<R>)
	{
		// The operands convert to R as in C++. A float operation computed in double and rounded
		// once is the float operation.
		using Computation = std::conditional_t<std::is_same_v<R, float>, double, R>;
		const auto operandOf = [](const Number& number)
			{
				return static_cast<Computation>(floatingPointOf<R>(number));
			};
		return static_cast<R>(calculateFloatingPoint(operandOf(left), operation, operandOf(right)));
	}
	else
	{
		if (const std::optional<Int64> result = checkedInt64Result(left, operation, right); result.has_value())
			return integerResultOf<R>(*result);
		const auto [negative, magnitude] = calculateIntegers(left, operation, right);
		return integerResult<R>(negative, magnitude);
	}
}


enum class Category: unsigned char
	/// The category of an operand type of arithmetic that has a type id.
{
	NONE,
	INTEGER,
	FLOATING_POINT
};


constexpr std::size_t TYPE_ID_COUNT = 256;
static_assert(std::numeric_limits<unsigned char>::max() < TYPE_ID_COUNT, "the categories must have an entry for every type id");


using Categories = std::array<Category, TYPE_ID_COUNT>;
	/// The category of each type id.


template <typename... Ts>
struct NumberTypes
	/// Number types with a type id, whose values are read without a virtual call.
{
	static constexpr void assign(Categories& categories, Category category)
		/// Assigns category to the type ids of Ts.
	{
		((categories[TYPE_ID<Ts>] = category), ...);
	}

	[[nodiscard]] static std::optional<Number> numberOf(const VarHolder* pHolder, unsigned char typeId)
		/// Returns the number held if typeId is the type id of one of Ts, otherwise no value.
	{
		return numberWithTypeId<Ts...>(pHolder, typeId);
	}

	[[nodiscard]] static unsigned char typeIdOf(const VarHolder& holder)
		/// Returns the type id of the one of Ts whose VarHolderImpl holder is, otherwise TYPE_ID_OTHER.
	{
		return typeIdOfHolder<Ts...>(holder, holder.type());
	}

	template <typename T>
	[[nodiscard]] static constexpr bool contains()
		/// Returns true if T is one of Ts.
	{
		return (std::is_same_v<T, Ts> || ...);
	}

	[[nodiscard]] static constexpr bool haveDistinctTypeIds()
		/// Returns true if each of Ts has a type id, and no two have the same.
	{
		std::array<unsigned char, sizeof...(Ts)> typeIds{TYPE_ID<Ts>...};
		std::ranges::sort(typeIds);
		return std::ranges::find(typeIds, Poco::Impl::TYPE_ID_OTHER) == typeIds.end() && std::ranges::adjacent_find(typeIds) == typeIds.end();
	}

	[[nodiscard]] static constexpr unsigned char maxTypeId()
		/// Returns the largest type id of Ts.
	{
		return std::max({TYPE_ID<Ts>...});
	}
};


template <typename... Ts, typename... Us>
[[nodiscard]] constexpr NumberTypes<Ts..., Us...> join(NumberTypes<Ts...> /*left*/, NumberTypes<Us...> /*right*/)
	/// Returns the list of the types of left followed by those of right.
{
	return {};
}


using Integers = NumberTypes<int, long, long long, short, signed char, unsigned, unsigned long, unsigned long long,
	unsigned short, unsigned char, char>;
using FloatingPoints = NumberTypes<double, float, long double>;
using Numbers = decltype(join(Integers(), FloatingPoints()));
	/// The number types of Foundation.
using OperandTypes = decltype(join(Numbers(), NumberTypes<bool>()));
	/// The types of the operands of arithmetic, where a bool is 0 or 1.
using IntegerOperands = decltype(join(Integers(), NumberTypes<bool>()));
	/// The integral types of the operands of arithmetic.


template <typename... Ts>
[[nodiscard]] constexpr bool listsEveryTypeWithTypeId()
	/// Returns true if Numbers has each of Ts that has a type id.
{
	return ((TYPE_ID<Ts> == Poco::Impl::TYPE_ID_OTHER || Numbers::contains<Ts>()) && ...);
}


// Only the arithmetic types can hold a number, and bool is not one.
static_assert(Numbers::haveDistinctTypeIds() &&
	listsEveryTypeWithTypeId<char, signed char, unsigned char, wchar_t, char8_t, char16_t, char32_t, short, unsigned short,
		int, unsigned, long, unsigned long, long long, unsigned long long, float, double, long double>(),
	"Numbers must list the type of each type id of a number once");


constexpr Categories CATEGORIES = []
	{
		Categories categories{};
		IntegerOperands::assign(categories, Category::INTEGER);
		FloatingPoints::assign(categories, Category::FLOATING_POINT);
		// Without small object optimization, every type id is TYPE_ID_OTHER.
		categories[Poco::Impl::TYPE_ID_OTHER] = Category::NONE;
		return categories;
	}();
	/// A table, so that the category of an operand is one load.


[[nodiscard]] bool holdsNumber(unsigned char typeId)
	/// Returns true if typeId is the type id of a number type. Without type ids, it is always false.
{
	return CATEGORIES[typeId] != Category::NONE && typeId != TYPE_ID<bool>;
}


[[nodiscard]] inline Number numberOfCategory(const VarHolder* pHolder, unsigned char typeId)
	/// Returns the number held; CATEGORIES[typeId] must not be Category::NONE.
	/// Inline, so that the number shortcuts of calculate() and operator <=> make no call.
{
	if (CATEGORIES[typeId] == Category::FLOATING_POINT) return FloatingPoints::numberOf(pHolder, typeId).value();
	return IntegerOperands::numberOf(pHolder, typeId).value();
}


using Calculator = Var (*)(const Number&, Impl::Operation, const Number&);
	/// A function that computes arithmetic in one result type.


constexpr std::size_t CALCULATORS_SIZE = OperandTypes::maxTypeId() + 1;


using Calculators = std::array<std::array<Calculator, CALCULATORS_SIZE>, CALCULATORS_SIZE>;
	/// The calculator of arithmetic by the type ids of the left and the right operand.


template <typename L, typename... Rs>
constexpr void assignCalculators(Calculators& calculators, NumberTypes<Rs...> /*rights*/)
	/// Assigns the calculator of arithmetic with L and each of Rs to calculators.
{
	((calculators[TYPE_ID<L>][TYPE_ID<Rs>] = &calculateIn<decltype(std::declval<L>() + std::declval<Rs>())>), ...);
}


template <typename... Ts>
[[nodiscard]] constexpr Calculators calculatorsOf(NumberTypes<Ts...> types)
	/// Returns the calculators of arithmetic with any two of Ts.
{
	Calculators calculators{};
	(assignCalculators<Ts>(calculators, types), ...);
	return calculators;
}


constexpr Calculators CALCULATORS = calculatorsOf(OperandTypes());
	/// The usual arithmetic conversions of C++ as a table of the functions that compute in the
	/// result type, so that the dispatch is one load.


[[nodiscard]] std::optional<Number> numberOf(const VarHolder* pHolder, unsigned char typeId)
	/// Returns the number held, or no value if the holder is null or holds no number.
{
	if (pHolder == nullptr) return std::nullopt;

	if (typeId != Poco::Impl::TYPE_ID_OTHER)
	{
		// Every number type with a type id is listed.
		return Numbers::numberOf(pHolder, typeId);
	}

	if (!pHolder->isNumeric()) return std::nullopt;

	if (pHolder->isInteger())
	{
		if (pHolder->isSigned()) return convertedValueOf<Int64>(pHolder);
		return convertedValueOf<UInt64>(pHolder);
	}
	if (pHolder->type() == typeid(long double))
	{
		// A holder without a type id may return typeid(long double) from type() without holding one.
		if (const auto* pLongDouble = dynamic_cast<const VarHolderImpl<long double>*>(pHolder); pLongDouble != nullptr)
			return pLongDouble->value();
	}

	return convertedValueOf<double>(pHolder);
}


template <typename I, typename F>
[[nodiscard]] std::partial_ordering compareIntegerWithFloatingPoint(I integer, F floatingPoint)
	/// Compares exactly, without rounding the integer to F.
{
	// A NaN follows every other number (see Impl::compareFloatingPoint()).
	if (std::isnan(floatingPoint)) return std::partial_ordering::less;

	// lowest() and max() + 1 = 2^digits are exact in F.
	constexpr F LOWER = static_cast<F>(std::numeric_limits<I>::lowest());
	constexpr F UPPER = static_cast<F>(std::uintmax_t{1} << (std::numeric_limits<I>::digits - 1)) * 2;
	if (floatingPoint >= UPPER) return std::partial_ordering::less;
	if (floatingPoint < LOWER) return std::partial_ordering::greater;

	const F truncated = std::trunc(floatingPoint);
	const auto order = integer <=> static_cast<I>(truncated);
	if (std::is_neq(order)) return order;
	return truncated <=> floatingPoint;
}


[[nodiscard]] std::partial_ordering reversed(std::partial_ordering order)
	/// Returns the order of the right operand relative to the left one.
{
	if (std::is_lt(order)) return std::partial_ordering::greater;
	if (std::is_gt(order)) return std::partial_ordering::less;
	return order;
}


template <typename F, typename I>
[[nodiscard]] std::partial_ordering compareFloatingPointWithInteger(F floatingPoint, I integer)
{
	return reversed(compareIntegerWithFloatingPoint(integer, floatingPoint));
}


[[nodiscard]] std::partial_ordering compareNumbers(const Number& left, const Number& right)
{
	return std::visit([](auto a, auto b) -> std::partial_ordering
		{
			using A = decltype(a);
			using B = decltype(b);
			if constexpr (std::is_integral_v<A> && std::is_integral_v<B>)
			{
				if (std::cmp_less(a, b)) return std::partial_ordering::less;
				if (std::cmp_greater(a, b)) return std::partial_ordering::greater;
				return std::partial_ordering::equivalent;
			}
			else if constexpr (std::is_integral_v<A>)
				return compareIntegerWithFloatingPoint(a, b);
			else if constexpr (std::is_integral_v<B>)
				return compareFloatingPointWithInteger(a, b);
			else
				return Impl::compareFloatingPoint(a, b);
		}, left, right);
}


[[nodiscard]] std::string stringOf(const VarHolder* pHolder)
{
	return convertedValueOf<std::string>(pHolder);
}


[[nodiscard]] std::weak_ordering compareOther(const VarHolder* pLeft, const VarHolder* pRight)
	/// Compares values of different types by their type, values of the same type by their string conversion.
{
	if (pLeft->type() != pRight->type())
		return pLeft->type().before(pRight->type()) ? std::weak_ordering::less : std::weak_ordering::greater;
	return stringOf(pLeft) <=> stringOf(pRight);
}


[[nodiscard]] Timestamp::TimeVal utcMicrosecondsOf(const VarHolder* pHolder)
	/// Returns the UTC time of a date and time value in microseconds since the epoch.
{
	Timestamp value(0);
	pHolder->convert(value);
	return value.epochMicroseconds();
}


[[nodiscard]] std::weak_ordering compareTimes(const VarHolder* pLeft, const VarHolder* pRight)
{
	const bool leftIsDateTime = pLeft->isDateTime();
	const bool rightIsDateTime = pRight->isDateTime();
	if (leftIsDateTime && rightIsDateTime)
		return utcMicrosecondsOf(pLeft) <=> utcMicrosecondsOf(pRight);
	if (leftIsDateTime != rightIsDateTime)
		return leftIsDateTime ? std::weak_ordering::less : std::weak_ordering::greater;
	return compareOther(pLeft, pRight);
}


[[nodiscard]] std::weak_ordering weakOrderingOf(std::partial_ordering order)
	/// Returns order, which compareNumbers() never gives as unordered.
{
	if (std::is_lt(order)) return std::weak_ordering::less;
	if (std::is_gt(order)) return std::weak_ordering::greater;
	if (std::is_eq(order)) return std::weak_ordering::equivalent;
	poco_bugcheck();
}


[[nodiscard]] double keyOfFloat(float value)
	/// Returns the double of the text of value, so that a float equals the double of the same text.
{
	if (!std::isfinite(value)) return value;
	std::string text;
	Impl::appendNumber(text, value);
	return strToDouble(text.c_str());
}


[[nodiscard]] Number numberKeyOf(const VarHolder* pHolder, unsigned char typeId)
	/// Returns the key of the number held in the order of two Vars; typeId must satisfy holdsNumber().
{
	if (typeId == TYPE_ID<float>) return keyOfFloat(valueOf<float>(pHolder));
	return numberOfCategory(pHolder, typeId);
}


[[nodiscard]] bool mayBeNumberText(const std::string& text)
	/// Returns false if text cannot be the text of a number as a Var gives it, without parsing it.
{
	if (text.empty()) return false;
	const char first = text.front();
	return Ascii::isDigit(first) || first == '-' || text == POCO_FLT_INF || text == POCO_FLT_NAN;
}


[[nodiscard]] std::optional<Number> numberOfText(const std::string& text)
	/// Returns the number whose text, as a Var gives it, is text, or no value. The number
	/// of the text of a float is the double of the text, as keyOfFloat() returns it.
{
	if (!mayBeNumberText(text)) return std::nullopt;

	const char first = text.front();
	const char* const pBegin = text.data();
	const char* const pEnd = pBegin + text.size();
	const char* const pDigits = (first == '-') ? pBegin + 1 : pBegin;
	// The text of a double beyond the ranges of Int64 and UInt64 has an exponent.
	if (pDigits != pEnd && std::all_of(pDigits, pEnd, Ascii::isDigit))
	{
		// An integer has no leading zeros.
		if (*pDigits == '0' && text != "0") return std::nullopt;
		if (first == '-')
		{
			Int64 value = 0;
			if (std::from_chars(pBegin, pEnd, value).ec == std::errc()) return value;
		}
		else
		{
			UInt64 value = 0;
			if (std::from_chars(pBegin, pEnd, value).ec == std::errc()) return value;
		}
		return std::nullopt;
	}

	// A text that is not a number parses as NaN, whose text is "nan".
	const double value = strToDouble(text.c_str());
	std::string canonical;
	Impl::appendNumber(canonical, value);
	if (canonical == text) return value;
	canonical.clear();
	Impl::appendNumber(canonical, strToFloat(text.c_str()));
	if (canonical == text) return value;
	return std::nullopt;
}


[[nodiscard]] bool isPlainText(const std::string& text)
	/// Returns true if text has the key of a string in the order of two Vars: numberOfText() rejects it
	/// by mayBeNumberText(), and it is neither "true" nor "false".
{
	return !mayBeNumberText(text) && text != "true" && text != "false";
}


class OrderKey
	/// The key of a value in the order of two Vars: its kind and, within the kind, its bool,
	/// number or text. Time and other values are compared through their holders.
{
public:
	OrderKey() = delete;
	OrderKey(const VarHolder* pHolder, unsigned char typeId);
	OrderKey(const OrderKey&) = delete;
	OrderKey(OrderKey&&) = delete;
	~OrderKey() = default;

	OrderKey& operator = (const OrderKey&) = delete;
	OrderKey& operator = (OrderKey&&) = delete;

	[[nodiscard]] std::weak_ordering compare(const OrderKey& other) const;
		/// Returns the order of this key relative to other.

private:
	void setText(const std::string& text);
		/// Sets the kind and the value of a text, which must outlive the key.

	const VarHolder* _pHolder;
	Kind _kind = Kind::EMPTY;
	bool _boolean = false;
	Number _number;
	std::string _convertedText;
	const std::string* _pText = nullptr;
};


OrderKey::OrderKey(const VarHolder* pHolder, unsigned char typeId):
	_pHolder(pHolder)
{
	if (pHolder == nullptr) return;
	if (holdsString(typeId))
	{
		setText(valueOf<std::string>(pHolder));
		return;
	}
	if (holdsNumber(typeId))
	{
		_kind = Kind::NUMBER;
		_number = numberKeyOf(pHolder, typeId);
		return;
	}
	if (const std::optional<Number> number = numberOf(pHolder, typeId); number.has_value())
	{
		_kind = Kind::NUMBER;
		_number = *number;
		// numberOf() holds a float exactly as a double.
		if (std::holds_alternative<double>(_number) && pHolder->type() == typeid(float))
			_number = keyOfFloat(static_cast<float>(std::get<double>(_number)));
		return;
	}
	_kind = kindOf(pHolder);
	if (_kind == Kind::BOOLEAN)
	{
		_boolean = convertedValueOf<bool>(pHolder);
	}
	else if (_kind == Kind::STRING)
	{
		_convertedText = stringOf(pHolder);
		setText(_convertedText);
	}
}


std::weak_ordering OrderKey::compare(const OrderKey& other) const
{
	if (_kind != other._kind) return _kind <=> other._kind;
	switch (_kind)
	{
	case Kind::EMPTY:
		return std::weak_ordering::equivalent;
	case Kind::BOOLEAN:
		return _boolean <=> other._boolean;
	case Kind::NUMBER:
		return weakOrderingOf(compareNumbers(_number, other._number));
	case Kind::STRING:
		return *_pText <=> *other._pText;
	case Kind::TIME:
		return compareTimes(_pHolder, other._pHolder);
	default:
		return compareOther(_pHolder, other._pHolder);
	}
}


void OrderKey::setText(const std::string& text)
{
	if (const std::optional<Number> number = numberOfText(text); number.has_value())
	{
		_kind = Kind::NUMBER;
		_number = *number;
	}
	else if (text == "true" || text == "false")
	{
		_kind = Kind::BOOLEAN;
		_boolean = (text == "true");
	}
	else
	{
		_kind = Kind::STRING;
		_pText = &text;
	}
}


template <typename T>
[[nodiscard]] std::partial_ordering compareNumberWith(const Number& number, const VarHolder* pHolder)
	/// Compares number with the value of pHolder converted to T.
{
	return compareNumbers(number, toNumber(convertedValueOf<T>(pHolder)));
}


[[nodiscard]] std::partial_ordering compareWithConversion(const VarHolder* pDriving,
	const std::optional<Number>& drivingNumber, const VarHolder* pConverted)
	/// Compares the driving value with the converted one, which converts to the type that the
	/// driving value requires; drivingNumber is the number that pDriving holds, if any.
{
	if (drivingNumber.has_value())
	{
		const std::type_info& type = pDriving->type();
		if (type == typeid(char)) return compareNumberWith<char>(*drivingNumber, pConverted);
		if (type == typeid(float)) return compareNumberWith<float>(*drivingNumber, pConverted);
		// The 64-bit types, so that the result does not depend on type ids; there is no conversion to long double.
		if (std::holds_alternative<Int64>(*drivingNumber))
			return compareNumberWith<Int64>(*drivingNumber, pConverted);
		if (std::holds_alternative<UInt64>(*drivingNumber))
			return compareNumberWith<UInt64>(*drivingNumber, pConverted);
		return compareNumberWith<double>(*drivingNumber, pConverted);
	}
	if (pDriving->isBoolean()) return convertedValueOf<bool>(pDriving) <=> convertedValueOf<bool>(pConverted);
	if (pDriving->isDateTime()) return utcMicrosecondsOf(pDriving) <=> utcMicrosecondsOf(pConverted);
	if (pDriving->isUUID())
		return std::compare_weak_order_fallback(convertedValueOf<UUID>(pDriving), convertedValueOf<UUID>(pConverted));
	return stringOf(pDriving) <=> stringOf(pConverted);
}


[[noreturn]] void throwUndefinedOperation(const Var& left, Impl::Operation operation, const Var& right)
	/// Throws the InvalidArgumentException of an operation that is not defined for the operands.
{
	throw InvalidArgumentException(Poco::format("Operator %s is not defined for %s and %s",
		std::string(symbolOf(operation)), left.typeName(), right.typeName()));
}


struct Operand
	/// An operand of arithmetic: the type id of its type, one of OperandTypes, and its value.
{
	unsigned char typeId;
	Number value;
};


[[nodiscard]] std::optional<Operand> operandOf(const VarHolder* pHolder, unsigned char typeId)
	/// Returns the operand that pHolder holds if it holds a number or a bool, otherwise no value.
	/// pHolder must not hold an enumeration.
{
	// Without small object optimization, the placeholder stores no type id.
	const unsigned char operandTypeId = (typeId == Poco::Impl::TYPE_ID_OTHER) ? OperandTypes::typeIdOf(*pHolder) : typeId;
	if (const std::optional<Number> value = OperandTypes::numberOf(pHolder, operandTypeId); value.has_value())
		return Operand{operandTypeId, *value};

	const std::optional<Number> number = numberOf(pHolder, typeId);
	if (!number.has_value()) return std::nullopt;
	return Operand{std::visit([](auto value) { return TYPE_ID<decltype(value)>; }, *number), *number};
}


[[nodiscard]] Operand convertedOperandOf(const VarHolder* pHolder, Category drivingCategory)
	/// Returns the operand of a value that is not a number or a bool, for a driving operand of
	/// drivingCategory: a string parsed as an Int64, a UInt64 or a double, any other value converted
	/// to a double for a floating-point driving operand, otherwise to an Int64.
	///
	/// Throws a SyntaxException if a string is not a number, and the exceptions of the conversion.
{
	if (pHolder->isString())
	{
		const std::string text = stringOf(pHolder);
		Int64 signedValue = 0;
		if (NumberParser::tryParse64(text, signedValue)) return Operand{TYPE_ID<Int64>, signedValue};
		UInt64 unsignedValue = 0;
		if (NumberParser::tryParseUnsigned64(text, unsignedValue)) return Operand{TYPE_ID<UInt64>, unsignedValue};
		return Operand{TYPE_ID<double>, NumberParser::parseFloat(text)};
	}
	if (drivingCategory == Category::FLOATING_POINT)
		return Operand{TYPE_ID<double>, convertedValueOf<double>(pHolder)};
	return Operand{TYPE_ID<Int64>, convertedValueOf<Int64>(pHolder)};
}


void checkIncrementOperand(const Var& value)
	/// Throws the exception of an increment or a decrement of value if it holds no number or bool.
{
	if (value.isEmpty())
		throw InvalidAccessException("Can not calculate with an empty value.");
	if (!value.isNumeric() && !value.isBoolean())
		throw InvalidArgumentException(Poco::format("Increment and decrement are not defined for %s", value.typeName()));
}


class JSONParser
	/// The parser of Var::parse(): a recursive-descent parser of
	/// JSON texts (RFC 8259) that builds the value while it reads.
{
public:
	JSONParser() = delete;
	explicit JSONParser(std::string_view json);
	JSONParser(const JSONParser&) = delete;
	JSONParser(JSONParser&&) = delete;
	~JSONParser() = default;

	JSONParser& operator = (const JSONParser&) = delete;
	JSONParser& operator = (JSONParser&&) = delete;

	[[nodiscard]] Var parse();
		/// Returns the value of the whole text.

private:
	static constexpr std::size_t MAX_DEPTH = 128;
		/// The deepest nesting of objects and arrays, which bounds the recursion.
	static constexpr unsigned char FIRST_UNESCAPED = 0x20;
		/// Characters below it must be escaped in a string.
	static constexpr std::size_t HEX_DIGITS = 4;
		/// The number of hexadecimal digits of a \u escape sequence.
	static constexpr std::size_t MAX_QUOTED_NUMBER_LENGTH = 40;
		/// The longest part of a number outside the range that the message quotes.
	static constexpr UTF16Char FIRST_HIGH_SURROGATE = 0xD800;
	static constexpr UTF16Char FIRST_LOW_SURROGATE = 0xDC00;
	static constexpr UTF16Char END_OF_LOW_SURROGATES = 0xE000;

	[[nodiscard]] Var parseValue(std::size_t depth);
	[[nodiscard]] Var parseObject(std::size_t depth);
	[[nodiscard]] Var parseArray(std::size_t depth);
	[[nodiscard]] std::string parseString();
	void parseEscape(std::string& result);
	void parseUnicodeEscape(std::string& result);
	[[nodiscard]] UTF16Char parseCodeUnit();
	[[nodiscard]] Var parseNumber();
	void parseLiteral(std::string_view literal);
	void skipWhiteSpace();
	[[nodiscard]] bool skipDigits();
	bool consume(char ch);
	void expect(char ch, const char* what);
	[[noreturn]] void fail(const char* what) const;
	[[noreturn]] void failOutOfRange(std::size_t start, const char* range) const;

	std::string_view _json;
	std::size_t _pos = 0;
};


JSONParser::JSONParser(std::string_view json):
	_json(json)
{
}


Var JSONParser::parse()
{
	Var value = parseValue(0);
	skipWhiteSpace();
	if (_pos != _json.size()) fail("text follows the value");
	return value;
}


Var JSONParser::parseValue(std::size_t depth)
{
	skipWhiteSpace();
	if (_pos == _json.size()) fail("a value is missing");
	switch (_json[_pos])
	{
	case '{':
		return parseObject(depth + 1);
	case '[':
		return parseArray(depth + 1);
	case '"':
		return parseString();
	case 't':
		parseLiteral("true");
		return true;
	case 'f':
		parseLiteral("false");
		return false;
	case 'n':
		parseLiteral("null");
		return Var();
	default:
		return parseNumber();
	}
}


Var JSONParser::parseObject(std::size_t depth)
{
	if (depth > MAX_DEPTH) fail("objects and arrays are nested too deeply");
	++_pos;
	DynamicStruct object;
	skipWhiteSpace();
	if (consume('}')) return object;
	do
	{
		skipWhiteSpace();
		if (_pos == _json.size() || _json[_pos] != '"') fail("a member name is missing");
		std::string name = parseString();
		skipWhiteSpace();
		expect(':', "':' is missing after a member name");
		object.insert(std::move(name), parseValue(depth));
		skipWhiteSpace();
	}
	while (consume(','));
	expect('}', "',' or '}' is missing");
	return object;
}


Var JSONParser::parseArray(std::size_t depth)
{
	if (depth > MAX_DEPTH) fail("objects and arrays are nested too deeply");
	++_pos;
	std::vector<Var> array;
	skipWhiteSpace();
	if (consume(']')) return array;
	do
	{
		array.push_back(parseValue(depth));
		skipWhiteSpace();
	}
	while (consume(','));
	expect(']', "',' or ']' is missing");
	return array;
}


std::string JSONParser::parseString()
{
	++_pos;
	std::string result;
	while (true)
	{
		const std::size_t start = _pos;
		while (_pos < _json.size() && _json[_pos] != '"' && _json[_pos] != '\\' &&
			static_cast<unsigned char>(_json[_pos]) >= FIRST_UNESCAPED)
		{
			++_pos;
		}
		result.append(_json.substr(start, _pos - start));
		if (_pos == _json.size()) fail("a string is not terminated");
		const char ch = _json[_pos++];
		if (ch == '"') return result;
		if (ch != '\\') fail("a control character in a string is not escaped");
		parseEscape(result);
	}
}


void JSONParser::parseEscape(std::string& result)
{
	if (_pos == _json.size()) fail("a string is not terminated");
	switch (_json[_pos++])
	{
	case '"':
		result += '"';
		break;
	case '\\':
		result += '\\';
		break;
	case '/':
		result += '/';
		break;
	case 'b':
		result += '\b';
		break;
	case 'f':
		result += '\f';
		break;
	case 'n':
		result += '\n';
		break;
	case 'r':
		result += '\r';
		break;
	case 't':
		result += '\t';
		break;
	case 'u':
		parseUnicodeEscape(result);
		break;
	default:
		fail("an escape sequence is not valid");
	}
}


void JSONParser::parseUnicodeEscape(std::string& result)
{
	std::array<UTF16Char, 2> units{parseCodeUnit(), 0};
	std::size_t count = 1;
	if (units[0] >= FIRST_HIGH_SURROGATE && units[0] < FIRST_LOW_SURROGATE)
	{
		if (!_json.substr(_pos).starts_with("\\u")) fail("a high surrogate is not followed by a low surrogate");
		_pos += 2;
		units[1] = parseCodeUnit();
		if (units[1] < FIRST_LOW_SURROGATE || units[1] >= END_OF_LOW_SURROGATES) fail("a high surrogate is not followed by a low surrogate");
		count = 2;
	}
	else if (units[0] >= FIRST_LOW_SURROGATE && units[0] < END_OF_LOW_SURROGATES)
	{
		fail("a low surrogate does not follow a high surrogate");
	}
	std::string utf8;
	UnicodeConverter::convert(units.data(), count, utf8);
	result.append(utf8);
}


UTF16Char JSONParser::parseCodeUnit()
{
	const std::string_view digits = _json.substr(_pos, HEX_DIGITS);
	unsigned value = 0;
	if (digits.size() != HEX_DIGITS || !std::ranges::all_of(digits, &Ascii::isHexDigit) ||
		!Poco::strToInt(digits.data(), digits.data() + digits.size(), value, NumberParser::NUM_BASE_HEX, 0))
	{
		fail("a \\u escape sequence needs four hexadecimal digits");
	}
	_pos += HEX_DIGITS;
	return static_cast<UTF16Char>(value);
}


Var JSONParser::parseNumber()
{
	const std::size_t start = _pos;
	consume('-');
	if (!consume('0') && !skipDigits()) fail("a value is not valid");
	bool isInteger = true;
	if (consume('.'))
	{
		isInteger = false;
		if (!skipDigits()) fail("a digit is missing after the decimal point");
	}
	if (consume('e') || consume('E'))
	{
		isInteger = false;
		if (!consume('+')) consume('-');
		if (!skipDigits()) fail("a digit is missing in the exponent");
	}
	const std::string_view number = _json.substr(start, _pos - start);
	// The syntax is checked, so a number that does not convert is out of range.
	if (isInteger)
	{
		const char* pBegin = number.data();
		const char* pEnd = number.data() + number.size();
		Int64 signedValue = 0;
		if (Poco::strToInt(pBegin, pEnd, signedValue, NumberParser::NUM_BASE_DEC, 0)) return signedValue;
		UInt64 unsignedValue = 0;
		if (Poco::strToInt(pBegin, pEnd, unsignedValue, NumberParser::NUM_BASE_DEC, 0)) return unsignedValue;
		failOutOfRange(start, "Int64 and UInt64");
	}
	double value = 0;
	if (!NumberParser::tryParseFloat(std::string(number), value)) failOutOfRange(start, "double");
	return value;
}


void JSONParser::parseLiteral(std::string_view literal)
{
	if (!_json.substr(_pos).starts_with(literal)) fail("a value is not valid");
	_pos += literal.size();
}


void JSONParser::skipWhiteSpace()
{
	while (_pos < _json.size() &&
		(_json[_pos] == ' ' || _json[_pos] == '\t' || _json[_pos] == '\n' || _json[_pos] == '\r'))
	{
		++_pos;
	}
}


bool JSONParser::skipDigits()
{
	const std::size_t start = _pos;
	while (_pos < _json.size() && Ascii::isDigit(_json[_pos])) ++_pos;
	return _pos != start;
}


bool JSONParser::consume(char ch)
{
	if (_pos == _json.size() || _json[_pos] != ch) return false;
	++_pos;
	return true;
}


void JSONParser::expect(char ch, const char* what)
{
	if (!consume(ch)) fail(what);
}


void JSONParser::fail(const char* what) const
{
	throw DataFormatException(Poco::format("Not a JSON text: %s at position %z", std::string(what), _pos));
}


void JSONParser::failOutOfRange(std::size_t start, const char* range) const
{
	const std::size_t length = _pos - start;
	std::string number(_json.substr(start, std::min(length, MAX_QUOTED_NUMBER_LENGTH)));
	if (length > MAX_QUOTED_NUMBER_LENGTH) number.append("...");
	throw DataFormatException(Poco::format("JSON number %s at position %z is outside the range of %s",
		number, start, std::string(range)));
}


} // namespace


Var::Var(const Var& other)
{
	if ((this != &other) && !other.isEmpty())
			construct(other);
}


Var::Var(Var&& other) noexcept
{
	_placeholder.take(other._placeholder);
}


Var& Var::operator = (const Var& rhs)
{
	if (this == &rhs) return *this;
	if (_placeholder.canTakeCloneOf(rhs._placeholder))
	{
		// rhs cannot live inside a leaf, and its clone cannot throw
		clear();
		construct(rhs);
		return *this;
	}
	if (_placeholder.holdsSameTypeAs(rhs._placeholder))
	{
		VarHolder& holder = _placeholder.nonEmptyContent();
		const VarHolder& source = rhs._placeholder.nonEmptyContent();
		if (holder.assignFrom(source)) return *this;
		// Replaces the elements of a container in place, which is safe only where neither Var is part of the other.
		if (!holdsAddress(&rhs) && !rhs.holdsAddress(this) && holder.assignContainerFrom(source)) return *this;
	}
	Var tmp(rhs);
	_placeholder.moveFrom(tmp._placeholder);
	return *this;
}


Var& Var::operator = (Var&& other) noexcept
{
	if (this == &other) return *this;
	if (_placeholder.holdsLeaf())
	{
		// other cannot live inside a leaf
		_placeholder.moveFrom(other._placeholder);
	}
	else
	{
		Var tmp(std::move(other));
		_placeholder.moveFrom(tmp._placeholder);
	}
	return *this;
}


Var Var::calculate(const Var& left, Impl::Operation operation, const Var& right, Driving driving)
{
	const unsigned char leftTypeId = left._placeholder.typeId();
	const unsigned char rightTypeId = right._placeholder.typeId();
	// Numbers and bools with a type id need no conversion, whichever operand drives.
	if (CATEGORIES[leftTypeId] != Category::NONE && CATEGORIES[rightTypeId] != Category::NONE)
	{
		return CALCULATORS[leftTypeId][rightTypeId](numberOfCategory(left.content(), leftTypeId), operation,
			numberOfCategory(right.content(), rightTypeId));
	}
	return calculateWithConversion(left, operation, right, driving);
}


Var Var::calculateWithConversion(const Var& left, Impl::Operation operation, const Var& right, Driving driving)
{
	const VarHolder* pLeft = left.content();
	const VarHolder* pRight = right.content();
	const unsigned char leftTypeId = left._placeholder.typeId();
	const unsigned char rightTypeId = right._placeholder.typeId();
	if (operation == Impl::Operation::ADD && holdsString(leftTypeId) && holdsString(rightTypeId))
	{
		const std::string& leftString = valueOf<std::string>(pLeft);
		const std::string& rightString = valueOf<std::string>(pRight);
		std::string result;
		result.reserve(leftString.size() + rightString.size());
		result.append(leftString).append(rightString);
		return result;
	}

	if (pLeft == nullptr || pRight == nullptr)
		throw InvalidAccessException("Can not calculate with an empty value.");

	const bool leftDrives = (driving == Driving::LEFT);
	const VarHolder* pDriving = leftDrives ? pLeft : pRight;
	// A number or a bool with a type id is not a string; this saves the virtual call.
	if (CATEGORIES[leftDrives ? leftTypeId : rightTypeId] == Category::NONE && pDriving->isString())
	{
		if (operation == Impl::Operation::ADD) return left.convert<std::string>() + right.convert<std::string>();
		throwUndefinedOperation(left, operation, right);
	}

	// Only a value without a type id can be an enumeration.
	if (leftTypeId == Poco::Impl::TYPE_ID_OTHER || rightTypeId == Poco::Impl::TYPE_ID_OTHER)
	{
		Var underlying;
		if (leftTypeId == Poco::Impl::TYPE_ID_OTHER && pLeft->cloneUnderlying(&underlying._placeholder) != nullptr)
		{
			return calculate(underlying, operation, right, driving);
		}
		if (rightTypeId == Poco::Impl::TYPE_ID_OTHER && pRight->cloneUnderlying(&underlying._placeholder) != nullptr)
		{
			return calculate(left, operation, underlying, driving);
		}
	}

	const std::optional<Operand> drivingOperand = leftDrives ? operandOf(pLeft, leftTypeId) : operandOf(pRight, rightTypeId);
	if (!drivingOperand.has_value()) throwUndefinedOperation(left, operation, right);
	const VarHolder* pOther = leftDrives ? pRight : pLeft;
	const std::optional<Operand> other = operandOf(pOther, leftDrives ? rightTypeId : leftTypeId);
	const Operand otherOperand = other.has_value() ? *other : convertedOperandOf(pOther, CATEGORIES[drivingOperand->typeId]);

	const Operand& leftOperand = leftDrives ? *drivingOperand : otherOperand;
	const Operand& rightOperand = leftDrives ? otherOperand : *drivingOperand;
	return CALCULATORS[leftOperand.typeId][rightOperand.typeId](leftOperand.value, operation, rightOperand.value);
}


Var& Var::assignResult(Impl::Operation operation, const Var& other, Driving driving)
{
	return *this = calculate(*this, operation, other, driving);
}


Var& Var::operator ++ ()
{
	checkIncrementOperand(*this);
	return *this += 1;
}


Var& Var::operator [] (const Var& key)
{
	// A char is an integer, but not an index.
	if (key.isInteger() && key.type() != typeid(char)) return getAt(key.convert<std::size_t>());
	if (key.isString()) return getAt(std::string_view(key.convert<std::string>()));
	throw InvalidArgumentException(Poco::format("A %s is neither an index nor a name", key.typeName()));
}


const Var& Var::operator [] (const Var& key) const
{
	// A char is an integer, but not an index.
	if (key.isInteger() && key.type() != typeid(char)) return getAt(key.convert<std::size_t>());
	if (key.isString()) return getAt(std::string_view(key.convert<std::string>()));
	throw InvalidArgumentException(Poco::format("A %s is neither an index nor a name", key.typeName()));
}


Var Var::operator ++ (int)
{
	Var previous(*this);
	++*this;
	return previous;
}


Var& Var::operator -- ()
{
	checkIncrementOperand(*this);
	return *this -= 1;
}


Var Var::operator -- (int)
{
	Var previous(*this);
	--*this;
	return previous;
}


std::partial_ordering Var::compare(const Var& left, const Var& right, Driving driving)
{
	if (driving == Driving::RIGHT) return reversed(compare(right, left, Driving::LEFT));

	const VarHolder* pLeft = left.content();
	const VarHolder* pRight = right.content();
	const unsigned char leftTypeId = left._placeholder.typeId();
	const unsigned char rightTypeId = right._placeholder.typeId();
	if (holdsString(leftTypeId) && holdsString(rightTypeId))
		return valueOf<std::string>(pLeft) <=> valueOf<std::string>(pRight);

	if (pLeft == nullptr || pRight == nullptr)
		return (pLeft == pRight) ? std::partial_ordering::equivalent : std::partial_ordering::unordered;

	// Only a failed conversion gives unordered; any other exception propagates.
	try
	{
		const std::optional<Number> leftNumber = numberOf(pLeft, leftTypeId);
		const std::optional<Number> rightNumber = numberOf(pRight, rightTypeId);
		if (leftNumber.has_value() && rightNumber.has_value())
			return compareNumbers(*leftNumber, *rightNumber);
		return compareWithConversion(pLeft, leftNumber, pRight);
	}
	catch (const BadCastException&)
	{
		return std::partial_ordering::unordered;
	}
	catch (const DataException&)
	{
		return std::partial_ordering::unordered;
	}
	catch (const RangeException&)
	{
		return std::partial_ordering::unordered;
	}
}


std::weak_ordering Var::operator <=> (const Var& other) const
{
	const unsigned char typeId = _placeholder.typeId();
	const unsigned char otherTypeId = other._placeholder.typeId();
	// Shortcuts that give the order of OrderKey without building the keys. A float takes OrderKey,
	// so that keyOfFloat() stays out of the shortcut and the shortcut stays small.
	if (holdsNumber(typeId) && holdsNumber(otherTypeId) && typeId != TYPE_ID<float> && otherTypeId != TYPE_ID<float>)
	{
		return weakOrderingOf(compareNumbers(numberOfCategory(content(), typeId),
			numberOfCategory(other.content(), otherTypeId)));
	}
	if (holdsString(typeId) && holdsString(otherTypeId))
	{
		const std::string& text = valueOf<std::string>(content());
		const std::string& otherText = valueOf<std::string>(other.content());
		if (text == otherText) return std::weak_ordering::equivalent;
		if (isPlainText(text) && isPlainText(otherText)) return text <=> otherText;
	}

	const OrderKey key(content(), typeId);
	const OrderKey otherKey(other.content(), otherTypeId);
	return key.compare(otherKey);
}


std::string Var::typeName(bool demangle) const
{
	const VarHolder* pHolder = content();
	return (pHolder != nullptr) ? demangle ? Poco::demangle(pHolder->type().name()) : pHolder->type().name() : std::string();
}


template <typename T, typename E>
VarHolderImpl<T>* Var::holderImpl(const std::string& errorMessage) const
{
	VarHolderImpl<T>* pHolderImpl = holderOf<T>();
	if (pHolderImpl != nullptr)
		return pHolderImpl;

	if (content() == nullptr)
		throwEmptyAccess();
	else
		throw E(errorMessage);
}


VarHolder* Var::contentOfType(const std::type_info& type, HolderCast holderCast) const
{
	VarHolder* pHolder = content();
	return (pHolder != nullptr && pHolder->type() == type) ? holderCast(pHolder) : nullptr;
}


void Var::throwEmptyConversion()
{
	throw InvalidAccessException("Can not convert empty value.");
}


void Var::throwEmptyAccess()
{
	throw InvalidAccessException("Can not access empty value.");
}


void Var::throwNullPointer()
{
	throw InvalidArgumentException("Can not create a Var from a null pointer.");
}


void Var::throwExtractError(const VarHolder* pHolder, const std::type_info& to)
{
	if (pHolder == nullptr)
		throw InvalidAccessException("Can not extract empty value.");
	else
		throw BadCastException("Can not convert " + Poco::demangle(pHolder->type().name()) + " to " + Poco::demangle(to.name()) + ".");
}


char& Var::at(std::size_t n)
{
	if (isString())
	{
		return holderImpl<std::string,
			InvalidAccessException>("Not a string.")->operator[](n);
	}

	throw InvalidAccessException("Not a string.");
}


std::string Var::toString() const
{
	return convert<std::string>();
}


Var Var::parse(std::string_view json)
{
	JSONParser parser(json);
	return parser.parse();
}


std::string Var::toString(const Var& any)
{
	std::string json;
	any.appendJSON(json);
	return json;
}


} // namespace Poco::Dynamic

