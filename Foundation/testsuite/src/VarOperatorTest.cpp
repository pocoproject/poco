//
// VarOperatorTest.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarOperatorTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "VarOperatorTest.h"
#include "VarTestSupport.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/UUID.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/NumberParser.h"
#include "Poco/NumericString.h"
#include "Poco/SharedPtr.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/Types.h"
#include "Poco/UTFString.h"
#include <cstddef>
#include <cstdlib>
#include <utility>
#include <type_traits>
#include <cmath>
#include <compare>
#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <typeinfo>
#include <vector>


using namespace Poco;
using namespace Poco::Dynamic;
using namespace VarTestSupport;


namespace {


enum class OperandKind
	/// The kinds of operands in the tables of the operator tests.
{
	EMPTY,
	BOOLEAN,
	SIGNED,
	UNSIGNED,
	FLOATING_POINT,
	LONG_DOUBLE,
	STRING
};


struct Operand
{
	Var value;
	OperandKind kind;
};


[[nodiscard]] std::vector<Operand> operandsOfEveryType(int number)
	/// Returns the single digit number held in each integer type, char among them, and floating-point
	/// type, as bool (number != 0), as its digit in a std::string, and an empty Var.
{
	return {
		{Var(), OperandKind::EMPTY},
		{Var(number != 0), OperandKind::BOOLEAN},
		{Var(static_cast<Poco::Int8>(number)), OperandKind::SIGNED},
		{Var(static_cast<Poco::Int16>(number)), OperandKind::SIGNED},
		{Var(static_cast<Poco::Int32>(number)), OperandKind::SIGNED},
		{Var(static_cast<Poco::Int64>(number)), OperandKind::SIGNED},
		{Var(static_cast<long>(number)), OperandKind::SIGNED},
		{Var(static_cast<long long>(number)), OperandKind::SIGNED},
		{Var(static_cast<char>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<Poco::UInt8>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<Poco::UInt16>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<Poco::UInt32>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<Poco::UInt64>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<unsigned long>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<unsigned long long>(number)), OperandKind::UNSIGNED},
		{Var(static_cast<float>(number)), OperandKind::FLOATING_POINT},
		{Var(static_cast<double>(number)), OperandKind::FLOATING_POINT},
		{Var(static_cast<long double>(number)), OperandKind::LONG_DOUBLE},
		{Var(std::to_string(number)), OperandKind::STRING}
	};
}


[[nodiscard]] std::partial_ordering expectedOrder(const Operand& left, const Operand& right, int number)
	/// Returns the order of left, an operand of operandsOfEveryType(6), relative to right, an operand
	/// of operandsOfEveryType(number): empty before bool before number, where the digit in a string
	/// is a number.
{
	const auto rankOfKind = [](OperandKind kind)
		{
			if (kind == OperandKind::EMPTY) return 0;
			if (kind == OperandKind::BOOLEAN) return 1;
			return 2;
		};
	if (rankOfKind(left.kind) != rankOfKind(right.kind)) return rankOfKind(left.kind) <=> rankOfKind(right.kind);
	// Both are empty, or both are true.
	if (rankOfKind(left.kind) < 2) return std::partial_ordering::equivalent;
	return 6 <=> number;
}


template <typename... Ts>
struct TypeList
{
};


using ArithmeticTypes = TypeList<bool, char, signed char, unsigned char, short, unsigned short, int, unsigned, long,
	unsigned long, long long, unsigned long long, float, double, long double>;


template <typename F, typename... Ts>
void visitHeld(const Var& value, F&& function, TypeList<Ts...> /*types*/)
	/// Calls function with the value held, which must have one of Ts.
{
	const bool visited = ((value.type() == typeid(Ts) && (function(value.extract<Ts>()), true)) || ...);
	if (!visited) throw BadCastException(value.typeName());
}


template <typename L, typename R>
[[nodiscard]] std::pair<const std::type_info*, Var> resultInCpp(L left, char symbol, R right)
	/// Returns the type and the value of left symbol right as C++ computes it, but with the exact
	/// value of an integer result, as an Int64 if the type of C++ does not hold it.
{
	using Result = decltype(left + right);
	if constexpr (std::is_floating_point_v<Result>)
	{
		const auto leftValue = static_cast<Result>(left);
		const auto rightValue = static_cast<Result>(right);
		switch (symbol)
		{
		case '+': return {&typeid(Result), leftValue + rightValue};
		case '-': return {&typeid(Result), leftValue - rightValue};
		case '*': return {&typeid(Result), leftValue * rightValue};
		case '/': return {&typeid(Result), leftValue / rightValue};
		default: return {&typeid(Result), std::fmod(leftValue, rightValue)};
		}
	}
	else
	{
		const auto leftValue = static_cast<Poco::Int64>(left);
		const auto rightValue = static_cast<Poco::Int64>(right);
		Poco::Int64 value = 0;
		switch (symbol)
		{
		case '+': value = leftValue + rightValue; break;
		case '-': value = leftValue - rightValue; break;
		case '*': value = leftValue * rightValue; break;
		case '/': value = leftValue / rightValue; break;
		default: value = leftValue % rightValue; break;
		}
		return {std::in_range<Result>(value) ? &typeid(Result) : &typeid(Poco::Int64), value};
	}
}


[[nodiscard]] std::string describe(const Var& left, const std::string& operation, const Var& right)
{
	const auto name = [](const Var& value) { return value.isEmpty() ? std::string("empty") : value.typeName(); };
	return name(left) + " " + operation + " " + name(right);
}


template <typename L, typename R>
[[nodiscard]] bool comparesAs(const L& left, const R& right, std::partial_ordering expected)
	/// Returns true if every comparison operator gives the result of the expected order.
{
	return (left == right) == std::is_eq(expected) &&
		(left != right) == std::is_neq(expected) &&
		(left < right) == std::is_lt(expected) &&
		(left <= right) == std::is_lteq(expected) &&
		(left > right) == std::is_gt(expected) &&
		(left >= right) == std::is_gteq(expected) &&
		(left <=> right) == expected;
}


[[nodiscard]] std::partial_ordering reversed(std::partial_ordering order)
	/// Returns the order of the operands swapped.
{
	if (std::is_lt(order)) return std::partial_ordering::greater;
	if (std::is_gt(order)) return std::partial_ordering::less;
	return order;
}


[[nodiscard]] std::vector<std::pair<Var, int>> specialNumbersWithRank()
	/// Returns the signed zeros, the infinities and the NaNs of the floating-point types and
	/// some other numbers, each with its rank in the order of Var: equivalent numbers have the
	/// same rank, a smaller number a smaller rank.
{
	constexpr double INF = std::numeric_limits<double>::infinity();
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
	return {
		{Var(-INF), 0}, {Var(-std::numeric_limits<float>::infinity()), 0}, {Var(-std::numeric_limits<long double>::infinity()), 0},
		{Var(std::numeric_limits<Poco::Int64>::min()), 1},
		{Var(-0.0), 2}, {Var(0.0), 2}, {Var(-0.0f), 2}, {Var(0.0L), 2}, {Var(0), 2},
		{Var(static_cast<Poco::UInt8>(0)), 2},
		{Var(6), 3}, {Var(6.0), 3}, {Var(static_cast<Poco::UInt64>(6)), 3},
		{Var(std::numeric_limits<Poco::UInt64>::max()), 4},
		{Var(INF), 5}, {Var(std::numeric_limits<float>::infinity()), 5}, {Var(std::numeric_limits<long double>::infinity()), 5},
		{Var(NAN_VALUE), 6}, {Var(-NAN_VALUE), 6}, {Var(std::numeric_limits<float>::quiet_NaN()), 6},
		{Var(std::numeric_limits<double>::signaling_NaN()), 6}, {Var(std::numeric_limits<long double>::quiet_NaN()), 6}
	};
}


template <typename F>
void visitValuesOfEveryType(int number, F&& function)
	/// Calls function with number in each arithmetic type, as bool (number != 0), as the char of
	/// its digit, as its text in std::string, std::string_view and a C string, and as a Timestamp.
{
	const std::string text = std::to_string(number);
	function(number != 0);
	function(static_cast<char>(number));
	function(static_cast<char>('0' + number));
	function(static_cast<signed char>(number));
	function(static_cast<unsigned char>(number));
	function(static_cast<short>(number));
	function(static_cast<unsigned short>(number));
	function(number);
	function(static_cast<unsigned>(number));
	function(static_cast<long>(number));
	function(static_cast<unsigned long>(number));
	function(static_cast<long long>(number));
	function(static_cast<unsigned long long>(number));
	function(static_cast<float>(number));
	function(static_cast<double>(number));
	function(static_cast<long double>(number));
	function(text);
	function(std::string_view(text));
	function(text.c_str());
	function(Timestamp(number));
}


[[nodiscard]] bool isNumber(OperandKind kind)
	/// Returns true if kind is an integer or a floating-point type.
{
	return kind != OperandKind::EMPTY && kind != OperandKind::BOOLEAN && kind != OperandKind::STRING;
}


template <typename T>
[[nodiscard]] long double numberOf(T value)
	/// Returns value as a number, a char as an unsigned byte. The numbers of the tables are exact
	/// in a long double.
{
	if constexpr (std::is_same_v<T, char>)
		return static_cast<unsigned char>(value);
	else
		return static_cast<long double>(value);
}


[[nodiscard]] std::partial_ordering orderOfNumbers(long double left, long double right)
	/// Returns the order of two numbers, where a NaN follows every other number and equals every NaN.
{
	if (std::isnan(left) || std::isnan(right)) return std::isnan(left) <=> std::isnan(right);
	return left <=> right;
}


template <typename T>
[[nodiscard]] std::partial_ordering orderOfConverted(const Var& var, const T& value)
	/// Returns the order of var, converted to the type that value requires, relative to value.
{
	if constexpr (std::is_same_v<T, bool>)
		return var.convert<bool>() <=> value;
	else if constexpr (std::is_same_v<T, char>)
		return orderOfNumbers(numberOf(var.convert<char>()), numberOf(value));
	else if constexpr (std::is_same_v<T, float>)
		return orderOfNumbers(numberOf(var.convert<float>()), numberOf(value));
	else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
		return orderOfNumbers(numberOf(var.convert<Poco::Int64>()), numberOf(value));
	else if constexpr (std::is_integral_v<T>)
		return orderOfNumbers(numberOf(var.convert<Poco::UInt64>()), numberOf(value));
	else if constexpr (std::is_floating_point_v<T>)
		return orderOfNumbers(numberOf(var.convert<double>()), numberOf(value));
	else if constexpr (std::is_convertible_v<const T&, std::string_view>)
	{
		const std::string text = var.convert<std::string>();
		return std::string_view(text) <=> std::string_view(value);
	}
	else
		return std::compare_weak_order_fallback(var.convert<T>(), value);
}


template <typename T>
[[nodiscard]] std::partial_ordering expectedOrderWithValue(const Operand& operand, int number, const T& value)
	/// Returns the order of operand, an operand of operandsOfEveryType(number), relative to value,
	/// which is not a Var: two strings and two numbers compare as they are, otherwise operand converts.
{
	if (operand.kind == OperandKind::EMPTY) return std::partial_ordering::unordered;
	if constexpr (std::is_convertible_v<const T&, std::string_view>)
	{
		const std::string text = std::to_string(number);
		if (operand.kind == OperandKind::STRING) return std::string_view(text) <=> std::string_view(value);
	}
	if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
	{
		if (isNumber(operand.kind)) return orderOfNumbers(numberOf(number), numberOf(value));
	}
	try
	{
		return orderOfConverted(operand.value, value);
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


template <typename T>
concept IsCompoundAssignableFromVar = requires (T& left, const Var& right) { left += right; };
	/// True if a T is a left operand of += with a Var right operand.


template <typename T>
concept HasArithmeticWithVar =
	requires (Var var, const T& value) { var + value; } || requires (Var var, const T& value) { value + var; } ||
	requires (Var var, const T& value) { var - value; } || requires (Var var, const T& value) { value - var; } ||
	requires (Var var, const T& value) { var * value; } || requires (Var var, const T& value) { value * var; } ||
	requires (Var var, const T& value) { var / value; } || requires (Var var, const T& value) { value / var; } ||
	requires (Var var, const T& value) { var % value; } || requires (Var var, const T& value) { value % var; } ||
	requires (Var var, const T& value) { var += value; } || requires (Var var, const T& value) { var -= value; } ||
	requires (Var var, const T& value) { var *= value; } || requires (Var var, const T& value) { var /= value; } ||
	requires (Var var, const T& value) { var %= value; };
	/// True if any arithmetic operator takes a Var and a T, in either order.


template <typename T>
concept IsAddableToVar = requires (Var var, const T& value) { var + value; };
	/// True if a T is a right operand of + with a Var left operand.


template <typename T>
concept IsSubtractableFromVar = requires (Var var, const T& value) { var - value; };
	/// True if a T is a right operand of - with a Var left operand.


template <typename T>
concept IsMultipliableWithVar = requires (Var var, const T& value) { var * value; };
	/// True if a T is a right operand of * with a Var left operand.


template <typename T>
concept IsAddAssignableToVar = requires (Var var, const T& value) { var += value; };
	/// True if a T is a right operand of += with a Var left operand.


template <typename T>
concept IsComparableWithVar = requires (const Var& var, const T& value) { var == value; value < var; };
	/// True if a Var and a T compare.


template <typename T>
concept IsComparableWithNullptr = requires (const T& value) { value == nullptr; } ||
	requires (const T& value) { nullptr == value; } || requires (const T& value) { value != nullptr; };
	/// True if a T compares with nullptr in either order.

}


VarOperatorTest::VarOperatorTest(const std::string& rName): CppUnit::TestCase(rName)
{
}


VarOperatorTest::~VarOperatorTest() = default;


void VarOperatorTest::testComparisonOperators()
{
	Var any1 = 1;
	const Var any2 = "1";
	assertTrue (any1 == any2);
	assertTrue (any1 == 1);
	assertTrue (1 == any1);
	assertTrue (any1 == "1");
	assertTrue ("1" == any1);
	assertTrue (any1 <= 1);
	assertTrue (1 >= any1);
	assertTrue (any1 <= 2);
	assertTrue (2 >= any1);
	assertTrue (any1 < 2);
	assertTrue (2 > any1);
	assertTrue (any1 > 0);
	assertTrue (0 < any1);
	assertTrue (any1 >= 1);
	assertTrue (1 <= any1);
	assertTrue (any1 >= 0);
	assertTrue (0 <= any1);

	any1 = 1L;
	assertTrue (any1 == any2);
	assertTrue (any1 == 1L);
	assertTrue (1L == any1);
	assertTrue (any1 == "1");
	assertTrue ("1" == any1);
	assertTrue (any1 != 2L);
	assertTrue (2L != any1);
	assertTrue (any1 != "2");
	assertTrue ("2" != any1);
	assertTrue (any1 <= 1L);
	assertTrue (1L >= any1);
	assertTrue (any1 <= 2L);
	assertTrue (2L >= any1);
	assertTrue (any1 < 2L);
	assertTrue (2L > any1);
	assertTrue (any1 > 0);
	assertTrue (0 < any1);
	assertTrue (any1 >= 1L);
	assertTrue (1L <= any1);
	assertTrue (any1 >= 0);
	assertTrue (0 <= any1);

	any1 = 0x31;
	assertTrue (any1 == '1');
	assertTrue ('1' == any1);
	assertTrue (any1 <= '1');
	assertTrue ('1' >= any1);
	assertTrue (any1 <= '2');
	assertTrue ('2' >= any1);
	assertTrue (any1 < '2');
	assertTrue ('2' > any1);
	assertTrue (any1 > 0);
	assertTrue (0 < any1);
	assertTrue (any1 >= '1');
	assertTrue ('1' <= any1);

	any1 = '1';
	assertTrue (any1 == '1');
	assertTrue ('1' == any1);
	assertTrue (any1 == "1");
	assertTrue ("1" == any1);
	assertTrue (any1 == Var(std::string("49")));
	assertTrue (any1 <= '1');
	assertTrue ('1' >= any1);
	assertTrue (any1 < '2');
	assertTrue ('2' > any1);
	assertTrue (any1 < "2");
	assertTrue (any1 >= "1");
	assertTrue (any1 == 0x31);
	assertTrue (0 < any1);

	any1 = "2";
	assertTrue (any1 != any2);
	assertTrue (any1 != 1);
	assertTrue (1 != any1);
	assertTrue (any1 != "1");
	assertTrue ("1" != any1);

	any1 = 1.5;
	assertTrue (any1 == 1.5);
	assertTrue (1.5 == any1);
	assertTrue (any1 == "1.5");
	assertTrue ("1.5" == any1);
	assertTrue (any1 != 2.5);
	assertTrue (2.5 != any1);
	assertTrue (any1 != "2.5");
	assertTrue ("2.5" != any1);
	assertTrue (any1 <= 1.5);
	assertTrue (1.5 >= any1);
	assertTrue (any1 <= 2.5);
	assertTrue (2.5 >= any1);
	assertTrue (any1 < 2.5);
	assertTrue (2.5 > any1);
	assertTrue (any1 > 0);
	assertTrue (0 < any1);
	assertTrue (any1 >= 1.5);
	assertTrue (1.5 <= any1);
	assertTrue (any1 >= 0);
	assertTrue (0 <= any1);

	any1 = 1.5f;
	assertTrue (any1 == 1.5f);
	assertTrue (1.5f == any1);
	assertTrue (any1 == "1.5");
	assertTrue ("1.5" == any1);
	assertTrue (any1 != 2.5f);
	assertTrue (2.5f != any1);
	assertTrue (any1 != "2.5");
	assertTrue ("2.5" != any1);
	assertTrue (any1 <= 1.5f);
	assertTrue (1.5f >= any1);
	assertTrue (any1 <= 2.5f);
	assertTrue (2.5f >= any1);
	assertTrue (any1 < 2.5f);
	assertTrue (2.5f > any1);
	assertTrue (any1 > 0);
	assertTrue (0 < any1);
	assertTrue (any1 >= 1.5f);
	assertTrue (1.5f <= any1);
	assertTrue (any1 >= 0);
	assertTrue (0 <= any1);
}


void VarOperatorTest::testArithmeticOperators()
{
	Var any1 = 1;
	Var any2 = 2;
	Var any3 = any1 + any2;
	assertTrue (any3 == 3);
	int i = 1;
	i += any1;
	assertTrue (2 == i);

	any1 = 3;
	assertTrue ((5 - any1) == 2);
	any2 = 5;
	any3 = any2 - any1;
	assertTrue (any3 == 2);
	any3 -= 1;
	assertTrue (any3 == 1);
	i = 5;
	i -= any1;
	assertTrue (2 == i);

	any1 = 3;
	assertTrue ((5 * any1) == 15);
	any2 = 5;
	any3 = any1 * any2;
	assertTrue (any3 == 15);
	any3 *= 3;
	assertTrue (any3 == 45);
	i = 5;
	i *= any1;
	assertTrue (15 == i);

	any1 = 3;
	assertTrue ((9 / any1) == 3);
	any2 = 9;
	any3 = any2 / any1;
	assertTrue (any3 == 3);
	any3 /= 3;
	assertTrue (any3 == 1);
	i = 9;
	i /= any1;
	assertTrue (3 == i);

	any1 = 1.0f;
	any2 = .5f;
	any3 = .0f;
	any3 = any1 + any2;
	assertTrue (any3 == 1.5f);
	any3 += .5f;
	assertTrue (any3 == 2.0f);

	any1 = 1.0;
	any2 = .5;
	any3 = 0.0;
	any3 = any1 + any2;
	assertTrue (any3 == 1.5);
	any3 += .5;
	assertTrue (any3 == 2.0);

	any1 = 1;
	any2 = "2";
	any3 = any1 + any2;
	assertTrue (any3 == 3);
	any3 = 7;
	any3 += any2;
	assertTrue (any3 == 9);
	assertTrue (1 + any3 == 10);

	any1 = "123";
	any2 = "456";
	any3 = any1 + any2;
	assertTrue (any3 == "123456");
	any2 = "789";
	any3 += any2;
	assertTrue (any3 == "123456789");
	assertTrue (("xyz" + any3) == "xyz123456789");

	try	{ any3 = any1 - any2; fail ("must fail"); }
	catch (InvalidArgumentException&){}

	try	{ any3 -= any2;	fail ("must fail");	}
	catch (InvalidArgumentException&){}

	try	{ any3 = any1 * any2; fail ("must fail"); }
	catch (InvalidArgumentException&){}

	try { any3 *= any2;	fail ("must fail");	}
	catch (InvalidArgumentException&){}

	try { any3 = any1 / any2; fail ("must fail"); }
	catch (InvalidArgumentException&){}

	try { any3 /= any2; fail ("must fail");	}
	catch (InvalidArgumentException&){}

	any1 = 10;

	assertTrue (any1++ == 10);
	assertTrue (any1 == 11);
	assertTrue (++any1 == 12);

	assertTrue (any1-- == 12);
	assertTrue (any1 == 11);
	assertTrue (--any1 == 10);

	any1 = 1.5;

	assertTrue (any1++ == 1.5);
	assertTrue (any1 == 2.5);
	assertTrue (++any1 == 3.5);

	assertTrue (any1-- == 3.5);
	assertTrue (any1 == 2.5);
	assertTrue (--any1 == 1.5);
}


void VarOperatorTest::testOperatorReturnTypes()
{
	Var value = 1;
	assertTrue ((std::is_same_v<decltype(value + value), Var>));
	assertTrue ((std::is_same_v<decltype(value - 1), Var>));
	assertTrue ((std::is_same_v<decltype(1 * value), Var>));
	assertTrue ((std::is_same_v<decltype(2.0 / value), Var>));
	assertTrue ((std::is_same_v<decltype(value++), Var>));
	assertTrue ((std::is_same_v<decltype(value--), Var>));
}


void VarOperatorTest::testArithmeticTable()
{
	struct Operation
	{
		char symbol;
		Var (*apply)(const Var&, const Var&);
	};
	const std::vector<Operation> operations{
		{'+', [](const Var& left, const Var& right) { return left + right; }},
		{'-', [](const Var& left, const Var& right) { return left - right; }},
		{'*', [](const Var& left, const Var& right) { return left * right; }},
		{'/', [](const Var& left, const Var& right) { return left / right; }},
		{'%', [](const Var& left, const Var& right) { return left % right; }}
	};

	std::vector<std::string> errors;
	for (const Operand& left: operandsOfEveryType(6))
	{
		for (const Operand& right: operandsOfEveryType(3))
		{
			for (const Operation& operation: operations)
			{
				const std::string what = describe(left.value, std::string(1, operation.symbol), right.value);
				const bool concatenates = left.kind == OperandKind::STRING && operation.symbol == '+';
				try
				{
					const Var result = operation.apply(left.value, right.value);
					if (concatenates)
					{
						if (result.type() != typeid(std::string) || result.toString() != "6" + right.value.toString())
							errors.push_back(what + " gives " + result.toString());
						continue;
					}
					if (left.kind == OperandKind::EMPTY || right.kind == OperandKind::EMPTY || left.kind == OperandKind::STRING)
					{
						errors.push_back(what + " does not throw");
						continue;
					}
					// A number or a bool parses the digit in a string as an Int64.
					const Var rightNumber = (right.kind == OperandKind::STRING) ?
						Var(static_cast<Poco::Int64>(3)) : right.value;
					std::pair<const std::type_info*, Var> expected;
					visitHeld(left.value, [&](auto leftValue)
						{
							visitHeld(rightNumber, [&](auto rightValue)
								{
									expected = resultInCpp(leftValue, operation.symbol, rightValue);
								}, ArithmeticTypes());
						}, ArithmeticTypes());
					if (result.type() != *expected.first || result != expected.second)
						errors.push_back(what + " gives " + result.typeName() + " " + result.toString());
				}
				catch (InvalidAccessException&)
				{
					if (left.kind != OperandKind::EMPTY && right.kind != OperandKind::EMPTY) errors.push_back(what + " throws InvalidAccessException");
				}
				catch (InvalidArgumentException&)
				{
					if (concatenates || left.kind != OperandKind::STRING || right.kind == OperandKind::EMPTY)
						errors.push_back(what + " throws InvalidArgumentException");
				}
			}
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " results differ, the first: " + errors.front());
}


void VarOperatorTest::testComparisonTable()
{
	std::vector<std::string> errors;
	for (const Operand& left: operandsOfEveryType(6))
	{
		for (const int number: {6, 3})
		{
			for (const Operand& right: operandsOfEveryType(number))
			{
				if (!comparesAs(left.value, right.value, expectedOrder(left, right, number)))
					errors.push_back(describe(left.value, "compared with", right.value) + " " + std::to_string(number));
			}
		}
	}

	const std::vector<std::pair<Var, int>> specialNumbers = specialNumbersWithRank();
	for (const auto& [left, leftRank]: specialNumbers)
	{
		for (const auto& [right, rightRank]: specialNumbers)
		{
			if (!comparesAs(left, right, leftRank <=> rightRank))
				errors.push_back(describe(left, "compared with", right) + " " + left.toString() + " " + right.toString());
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons differ, the first: " + errors.front());
}


void VarOperatorTest::testComparisonWithValueTable()
{
	constexpr int NUMBER = 6;
	const UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	std::vector<std::string> errors;
	for (const Operand& operand: operandsOfEveryType(NUMBER))
	{
		const auto compareWith = [&operand, &errors](const auto& value)
			{
				const std::partial_ordering expected = expectedOrderWithValue(operand, NUMBER, value);
				if (!comparesAs(operand.value, value, expected) || !comparesAs(value, operand.value, reversed(expected)))
					errors.push_back(describe(operand.value, "compared with", Var(value)) + " " + Var(value).toString());
			};
		for (const int number: {0, 3, 6, 10})
		{
			visitValuesOfEveryType(number, compareWith);
		}
		compareWith('\xff');
		compareWith(-1);
		compareWith(std::numeric_limits<float>::quiet_NaN());
		compareWith(std::numeric_limits<double>::quiet_NaN());
		compareWith(std::numeric_limits<long double>::quiet_NaN());
		compareWith(std::string("abc"));
		compareWith(uuid);
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons differ, the first: " + errors.front());
}


void VarOperatorTest::testOperatorsWithBuiltinOperand()
{
	Var price = 9.99;
	price *= 2;
	assertTrue (price.type() == typeid(double));
	assertEqualDelta (19.98, price.extract<double>(), 1e-12);

	assertFalse (Var(2.5) == 2);
	assertFalse (2 == Var(2.5));
	assertTrue (Var(2.5) != 2);
	assertTrue (Var(2.5) > 2);
	assertTrue (2 < Var(2.5));

	const Var half = 1 + Var(0.5);
	assertTrue (half.type() == typeid(double));
	assertTrue (half == 1.5);
	assertTrue (Var(0.5) + 1 == 1.5);

	assertTrue (Var(std::string("abc")) + "!" == "abc!");
	assertTrue ("x" + Var(std::string("y")) == "xy");
	assertTrue (std::string("x") + Var(std::string("y")) == "xy");

	// A std::string_view operand is a string, not a Var holding a std::string_view.
	const Var text = std::string("x");
	assertTrue (text == std::string_view("x"));
	assertTrue (std::string_view("x") == text);
	assertTrue (text < std::string_view("y"));
	assertTrue (std::string_view("w") < text);
	const Var appended = text + std::string_view("y");
	assertTrue (appended.type() == typeid(std::string));
	assertTrue (appended == "xy");
	assertTrue (std::string_view("w") + text == "wx");

	// A type with a conversion operator to Var compares as the Var it converts to.
	assertTrue (Var(7) == ConvertsToVar());
	assertTrue (ConvertsToVar() == Var(7));
	assertTrue (Var(6) < ConvertsToVar());

	int sum = 5;
	sum += Var(2.5);
	assertEqual (7, sum);
	Poco::Int8 small = 100;
	assertTrue (throws<RangeException>([&small] { return small += Var(100); }));
	assertEqual (100, small);
	Poco::UInt8 unsignedSmall = 3;
	assertTrue (throws<RangeException>([&unsignedSmall] { return unsignedSmall -= Var(5); }));
	double quotient = 1;
	quotient /= Var(0);
	assertTrue (std::isinf(quotient));
}


void VarOperatorTest::testArithmeticOfMixedVars()
{
	const Var sum = Var(1) + Var(2.5);
	assertTrue (sum.type() == typeid(double));
	assertTrue (sum == 3.5);
	const Var reversed = Var(2.5) + Var(1);
	assertTrue (reversed.type() == typeid(double));
	assertTrue (reversed == 3.5);

	// Var::parse() holds an integer that fits as Int64, so 3 - 5 is -2.
	const Var parsed = Var::parse("[3,5]");
	const Var difference = parsed[0] - parsed[1];
	assertTrue (difference.type() == typeid(Poco::Int64));
	assertTrue (difference == -2);

	const Var bytes = Var(static_cast<Poco::UInt8>(97)) - Var(static_cast<Poco::UInt8>(100));
	assertTrue (bytes.type() == typeid(int));
	assertTrue (bytes == -3);
	const Var parsedString = Var(1) + Var(std::string("2"));
	assertTrue (parsedString.type() == typeid(Poco::Int64));
	assertTrue (parsedString == 3);

	const Var longDouble = Var(1.5L) + 1;
	assertTrue (longDouble.type() == typeid(long double));
	assertTrue (longDouble.extract<long double>() == 2.5L);
}


void VarOperatorTest::testIntegerArithmeticIsChecked()
{
	static constexpr Poco::Int64 MAX = std::numeric_limits<Poco::Int64>::max();
	static constexpr Poco::Int64 MIN = std::numeric_limits<Poco::Int64>::min();
	static constexpr Poco::UInt64 UMAX = std::numeric_limits<Poco::UInt64>::max();

	// A result outside the range of Int64 is a UInt64 if it fits.
	const Var aboveMax = Var(MAX) + 1;
	assertTrue (aboveMax.type() == typeid(Poco::UInt64));
	assertTrue (aboveMax == static_cast<Poco::UInt64>(1) << 63);
	assertTrue ((Var(MAX) + Var(static_cast<Poco::Int64>(1))).type() == typeid(Poco::UInt64));
	assertTrue (throws<RangeException>([] { return Var(MIN) - 1; }));
	assertTrue (Var(MAX) * 2 == UMAX - 1);
	assertTrue ((Var(MIN) * -1).type() == typeid(Poco::UInt64));
	assertTrue (Var(MIN) * -1 == static_cast<Poco::UInt64>(1) << 63);
	assertTrue (Var(MIN) / -1 == static_cast<Poco::UInt64>(1) << 63);
	assertTrue (Var(MIN) + MAX == -1);
	assertTrue (Var(MAX) - MAX == 0);
	assertTrue (Var(MIN) / 1 == MIN);
	assertTrue (Var(MIN + 1) + Var(-1) == MIN);
	assertTrue (throws<RangeException>([] { return Var(MIN) + Var(-1); }));
	assertTrue ((Var(MAX) - Var(-1)).type() == typeid(Poco::UInt64));
	assertTrue (Var(0) - Var(MIN) == static_cast<Poco::UInt64>(1) << 63);
	assertTrue ((Var(MIN / 2) * 2).type() == typeid(Poco::Int64));
	assertTrue (Var(MIN / 2) * 2 == MIN);
	assertTrue (throws<RangeException>([] { return Var(MIN) * 2; }));

	assertTrue (throws<RangeException>([] { return Var(UMAX) + Var(static_cast<Poco::UInt64>(1)); }));
	assertTrue (throws<RangeException>([] { return Var(UMAX) + Var(1); }));
	// A negative result of unsigned operands is an Int64.
	const Var belowZero = Var(static_cast<Poco::UInt64>(3)) - Var(static_cast<Poco::UInt64>(5));
	assertTrue (belowZero.type() == typeid(Poco::Int64));
	assertTrue (belowZero == -2);
	assertTrue (throws<RangeException>(
		[] { return Var(static_cast<Poco::UInt64>(1) << 32) * Var(static_cast<Poco::UInt64>(1) << 32); }));
	assertTrue (Var(UMAX) * Var(static_cast<Poco::UInt64>(1)) == UMAX);

	const Var unsignedSum = Var(UMAX) + Var(-1);
	assertTrue (unsignedSum.type() == typeid(Poco::UInt64));
	assertTrue (unsignedSum == UMAX - 1);
	const Var mixed = Var(static_cast<Poco::Int64>(-2)) + Var(static_cast<Poco::UInt64>(5));
	assertTrue (mixed.type() == typeid(Poco::UInt64));
	assertTrue (mixed == 3);

	Var value = UMAX;
	assertTrue (throws<RangeException>([&value] { return value += 1; }));
	assertTrue (value.type() == typeid(Poco::UInt64));
	assertTrue (value == UMAX);
}


void VarOperatorTest::testDivisionByZero()
{
	assertTrue (throws<InvalidArgumentException>([] { return Var(1) / Var(0); }));
	assertTrue (throws<InvalidArgumentException>(
		[] { return Var(static_cast<Poco::UInt8>(1)) / Var(static_cast<Poco::UInt8>(0)); }));
	assertTrue (throws<InvalidArgumentException>([] { return 1 / Var(0); }));
	Var value = 1;
	assertTrue (throws<InvalidArgumentException>([&value] { return value /= 0; }));
	assertTrue (value == 1);

	const Var positive = Var(1.0) / Var(0);
	assertTrue (positive.type() == typeid(double));
	assertTrue (std::isinf(positive.extract<double>()) && positive.extract<double>() > 0);
	const Var negative = Var(-1) / Var(0.0);
	assertTrue (std::isinf(negative.extract<double>()) && negative.extract<double>() < 0);
	assertTrue (std::isnan((Var(0.0) / Var(0.0)).extract<double>()));
	assertTrue (std::isinf((Var(1.0L) / Var(0)).extract<long double>()));
}


void VarOperatorTest::testModuloOperator()
{
	assertTrue (Var(7) % 3 == 1);
	assertTrue (Var(-7) % 3 == -1);
	assertTrue (Var(std::numeric_limits<Poco::Int64>::min()) % -1 == 0);
	assertTrue (throws<InvalidArgumentException>([] { return Var(7) % Var(0); }));
	assertTrue (throws<InvalidArgumentException>(
		[] { return Var(static_cast<Poco::UInt64>(7)) % Var(static_cast<Poco::UInt64>(0)); }));

	const Var remainder = Var(7.5) % 2;
	assertTrue (remainder.type() == typeid(double));
	assertTrue (remainder == 1.5);
	assertTrue (std::isnan((Var(7.5) % Var(0.0)).extract<double>()));

	Var value = 7;
	value %= 4;
	assertTrue (value == 3);
	int builtin = 7;
	builtin %= Var(4);
	assertEqual (3, builtin);
	assertTrue (10 % Var(4) == 2);
}


void VarOperatorTest::testIncrementAndDecrement()
{
	Var big = static_cast<Poco::Int64>(3000000000);
	++big;
	assertTrue (big.type() == typeid(Poco::Int64));
	assertTrue (big == static_cast<Poco::Int64>(3000000001));

	Var number = 5;
	const Var previous = number++;
	assertTrue (previous.type() == typeid(int));
	assertTrue (previous == 5);
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 6);
	assertTrue (--number == 5);
	assertTrue (number.type() == typeid(int));

	// A small integer type promotes to int, as in C++.
	Var byte = static_cast<Poco::UInt8>(255);
	++byte;
	assertTrue (byte.type() == typeid(int));
	assertTrue (byte == 256);
	Var lowest = static_cast<Poco::Int8>(-128);
	lowest--;
	assertTrue (lowest.type() == typeid(int));
	assertTrue (lowest == -129);
	Var aboveSigned = static_cast<Poco::UInt64>(1) << 63;
	++aboveSigned;
	assertTrue (aboveSigned.type() == typeid(Poco::UInt64));
	assertTrue (aboveSigned == (static_cast<Poco::UInt64>(1) << 63) + 1);

	Var fraction = 2.5;
	++fraction;
	assertTrue (fraction.type() == typeid(double));
	assertTrue (fraction == 3.5);

	Var top = std::numeric_limits<Poco::UInt64>::max();
	assertTrue (throws<RangeException>([&top] { return ++top; }));
	assertTrue (top.type() == typeid(Poco::UInt64));
	assertTrue (top == std::numeric_limits<Poco::UInt64>::max());
	Var zero = static_cast<Poco::UInt64>(0);
	zero--;
	assertTrue (zero.type() == typeid(Poco::Int64));
	assertTrue (zero == -1);

	Var flag = true;
	++flag;
	assertTrue (flag.type() == typeid(int));
	assertTrue (flag == 2);
	Var text = std::string("3");
	assertTrue (throws<InvalidArgumentException>([&text] { return ++text; }));
	assertTrue (text == "3");
	Var time = DateTime(2026, 12, 11);
	assertTrue (throws<InvalidArgumentException>([&time] { return time--; }));
	Var empty;
	assertTrue (throws<InvalidAccessException>([&empty] { return empty++; }));
	assertTrue (throws<InvalidAccessException>([&empty] { return --empty; }));
	assertTrue (empty.isEmpty());
}


void VarOperatorTest::testComparisonOrder()
{
	assertTrue (Var(2) < Var(10));
	assertTrue (Var(std::string("10")) > Var(std::string("2")));

	assertTrue (Var() == Var());
	assertTrue (Var() <= Var());
	assertTrue (Var() >= Var());
	assertFalse (Var() < Var());
	assertTrue (Var(false) < Var(true));
	assertTrue (Var(true) != Var(1));

	assertTrue (Var(2) == Var(2.0));
	assertTrue (Var(1.5f) == Var(1.5L));
	assertTrue (Var(-0.0) == Var(0));
	assertTrue (Var(static_cast<Poco::Int8>(-1)) < Var(static_cast<Poco::UInt64>(0)));
	assertTrue (Var(std::numeric_limits<Poco::UInt64>::max()) > Var(static_cast<Poco::Int64>(-1)));
	assertTrue (Var(1e300) > Var(std::numeric_limits<Poco::UInt64>::max()));
	assertTrue (Var(static_cast<Poco::Int64>(9007199254740993)) > Var(9007199254740992.0));
	assertTrue (Var(static_cast<Poco::UInt64>(9007199254740992)) == Var(9007199254740992.0));
	assertTrue (Var(-2.5) < Var(-2));

	// A NaN follows every other number and equals every NaN, also with a built-in operand.
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
	const Var nan = NAN_VALUE;
	assertTrue (nan == nan);
	assertTrue (nan == NAN_VALUE);
	assertTrue (NAN_VALUE == nan);
	assertTrue (nan == std::numeric_limits<float>::quiet_NaN());
	assertTrue (Var(std::numeric_limits<float>::quiet_NaN()) == std::numeric_limits<float>::quiet_NaN());
	assertTrue (nan != 1.0);
	assertTrue (nan > Var(1));
	assertTrue (nan > std::numeric_limits<double>::infinity());
	assertTrue (Var(1.0) < NAN_VALUE);
	assertTrue (Var(1.0) < nan);
	assertTrue (nan < Var(std::string()));
	assertTrue ((nan <=> Var(1)) == std::weak_ordering::greater);
	assertTrue ((nan <=> NAN_VALUE) == std::partial_ordering::equivalent);
	assertTrue ((Var(1.5) <=> NAN_VALUE) == std::partial_ordering::less);

	assertTrue (Var(DateTime(2026, 1, 1)) == Var(DateTime(2026, 1, 1).timestamp()));
	assertTrue (Var(DateTime(2026, 1, 1)) == Var(LocalDateTime(3600, DateTime(2026, 1, 1))));
	assertTrue (Var(DateTime(2026, 1, 1)) < Var(DateTime(2026, 1, 2)));

	assertTrue (Var(std::vector<Var>{1, 2}) == Var(std::vector<Var>{1, 2}));
	assertTrue (Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf6")) < Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf7")));

	// The kinds in order: empty, bool, number, string, date and time, other.
	assertTrue (Var() < Var(false));
	assertTrue (Var(true) < Var(0));
	assertTrue (Var(100) < Var(std::string("a")));
	assertTrue (nan == Var(std::numeric_limits<float>::quiet_NaN()));
	assertTrue (Var(std::string("z")) < Var(DateTime(1970, 1, 1)));
	assertTrue (Var(DateTime(2026, 1, 1)) < Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf6")));
	// Two values of another kind and of the same type compare by their string conversion.
	const Var pair(std::pair<int, int>(1, 2));
	assertTrue (throws<BadCastException>([&pair] { return pair == pair; }));
}


void VarOperatorTest::testSortMixedValues()
{
	const UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	constexpr double INF = std::numeric_limits<double>::infinity();
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
	std::vector<Var> values{Var(std::string("b")), Var(NAN_VALUE), Var(3), Var(), Var(true), Var(uuid), Var(2.5),
		Var(DateTime(2026, 1, 2)), Var(false), Var(INF), Var(static_cast<Poco::Int8>(-1)), Var(std::string("10")),
		Var(static_cast<Poco::UInt64>(9007199254740992)), Var(9007199254740992.0),
		Var(std::numeric_limits<float>::quiet_NaN()),
		Var(static_cast<Poco::Int64>(9007199254740993)), Var(Timestamp(0)), Var('a'), Var(-INF), Var(std::string()),
		Var(),
		Var(-0.0), Var(0), Var(0.0), Var(1.5L)};
	const std::vector<Var> expected{Var(), Var(), Var(false), Var(true), Var(-INF), Var(-1), Var(0), Var(0), Var(0),
		Var(1.5), Var(2.5), Var(3), Var(10), Var('a'), Var(9007199254740992.0), Var(9007199254740992.0),
		Var(static_cast<Poco::Int64>(9007199254740993)), Var(INF), Var(NAN_VALUE), Var(NAN_VALUE), Var(std::string()),
		Var(std::string("b")), Var(Timestamp(0)), Var(DateTime(2026, 1, 2)), Var(uuid)};

	std::ranges::sort(values);
	assertTrue (std::ranges::is_sorted(values));
	assertEqual (expected.size(), values.size());
	for (std::size_t i = 0; i < values.size(); ++i)
	{
		if (values[i] != expected[i])
			failmsg("position " + std::to_string(i) + " holds " + values[i].toString());
	}

	// A strict weak order: irreflexive, transitive, and incomparability is transitive.
	const auto less = [](const Var& a, const Var& b) { return a < b; };
	const auto equivalent = [](const Var& a, const Var& b) { return a == b; };
	const auto incomparable = [&less](const Var& a, const Var& b) { return !less(a, b) && !less(b, a); };
	std::vector<std::string> errors;
	for (const Var& a: values)
	{
		if (less(a, a)) errors.push_back(describe(a, "less than itself", a));
		for (const Var& b: values)
		{
			const int outcomes = less(a, b) + equivalent(a, b) + less(b, a);
			if (outcomes != 1 || less(a, b) != (b > a) || equivalent(a, b) != incomparable(a, b))
				errors.push_back(describe(a, "compared with", b));
			for (const Var& c: values)
			{
				if ((less(a, b) && less(b, c) && !less(a, c)) ||
					(incomparable(a, b) && incomparable(b, c) && !incomparable(a, c)))
					errors.push_back(describe(a, "not transitive with", b) + " and " + c.typeName());
			}
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons are not a strict weak order, the first: " + errors.front());
}


void VarOperatorTest::testStandardComparators()
{
	// With a conversion to a pointer, libstdc++ compares addresses in std::less<>.
	constexpr bool CONVERTS_TO_POINTER = std::is_convertible_v<Var, const volatile void*>;
	assertTrue (!CONVERTS_TO_POINTER);

	const std::vector<Var> ascending{Var(10), Var(20), Var(30)};
	const std::vector<Var> descending{Var(30), Var(20), Var(10)};
	std::vector<Var> values{Var(30), Var(10), Var(20)};
	std::ranges::sort(values);
	assertTrue (values == ascending);
	std::sort(values.begin(), values.end(), std::greater<>());
	assertTrue (values == descending);
	assertTrue (std::less<>()(Var(2), Var(10)));
	assertTrue (std::ranges::less()(Var(2), Var(10)));
	assertTrue (!std::ranges::greater()(Var(2), Var(10)));
}


void VarOperatorTest::testNullptrIsNotAValue()
{
	constexpr bool CONSTRUCTIBLE = std::is_constructible_v<Var, std::nullptr_t>;
	constexpr bool CONVERTIBLE = std::is_convertible_v<std::nullptr_t, Var>;
	constexpr bool ASSIGNABLE = std::is_assignable_v<Var&, std::nullptr_t>;
	constexpr bool COMPARABLE = IsComparableWithNullptr<Var>;
	assertTrue (!CONSTRUCTIBLE);
	assertTrue (!CONVERTIBLE);
	assertTrue (!ASSIGNABLE);
	assertTrue (!COMPARABLE);
}


void VarOperatorTest::testNullCharPointerOperandThrows()
{
	const char* pNull = nullptr;
	const Var text("abc");
	const Var number(1);
	for (const Var& value: {text, number})
	{
		assertTrue (throws<InvalidArgumentException>([&] { return value == pNull; }));
		assertTrue (throws<InvalidArgumentException>([&] { return value != pNull; }));
		assertTrue (throws<InvalidArgumentException>([&] { return value < pNull; }));
		assertTrue (throws<InvalidArgumentException>([&] { return value <=> pNull; }));
		assertTrue (throws<InvalidArgumentException>([&] { return pNull == value; }));
		assertTrue (throws<InvalidArgumentException>([&] { return pNull < value; }));
		assertTrue (throws<InvalidArgumentException>([&] { return value + pNull; }));
		assertTrue (throws<InvalidArgumentException>([&] { return pNull + value; }));
		assertTrue (throws<InvalidArgumentException>([&] { return value - pNull; }));
		Var target(value);
		assertTrue (throws<InvalidArgumentException>([&] { target += pNull; }));
		assertTrue (target == value);
	}
}


void VarOperatorTest::testCompareStringWithStringOperand()
{
	const Var text(std::string("abc"));
	assertTrue (text == "abc");
	assertTrue (text == std::string("abc"));
	assertTrue (text == std::string_view("abc"));
	assertTrue (text != "abd");
	assertTrue (text != "ab");
	assertTrue (text < "abd");
	assertTrue (text > std::string_view("ab"));
	assertTrue (std::is_eq(text <=> std::string("abc")));
	assertTrue ("abd" > text);

	char buffer[] = "abc";
	const char* pBuffer = buffer;
	assertTrue (text == pBuffer);
	assertTrue (text == buffer);

	const std::string withNul("a\0b", 3);
	const Var textWithNul(withNul);
	assertTrue (textWithNul == withNul);
	assertTrue (textWithNul != "a");
	assertTrue (textWithNul > "a");
}


void VarOperatorTest::testLogicalOperatorsConvertToBool()
{
	assertTrue (Var(1) && Var("yes"));
	assertTrue (!(Var(0.0) || Var("false")));
	assertTrue (Var(true) || Var());
	assertTrue (!(Var(false) && Var()));
	assertTrue (throws<InvalidAccessException>([] { return Var() || Var(true); }));
	assertTrue (throws<InvalidAccessException>([] { return Var() && true; }));
	assertTrue (throws<InvalidAccessException>([] { return !Var(); }));
	assertTrue (throws<InvalidAccessException>([] { return Var(false) || Var(); }));
	assertTrue (throws<InvalidAccessException>([] { return Var(true) && Var(); }));

	int evaluated = 0;
	const auto right = [&evaluated] { ++evaluated; return Var(true); };
	assertTrue (Var(true) || right());
	assertTrue (!(Var(false) && right()));
	assertEqual (0, evaluated);
}


void VarOperatorTest::testCompareWithEnumerator()
{
	const Var small(Number::SMALL);
	assertTrue (small == Number::SMALL);
	assertTrue (small != Number::BIG);
	assertTrue (Number::SMALL == small);
	assertTrue (small < Number::BIG);
	assertTrue (Number::BIG > small);
	assertTrue (small == 32);
}


void VarOperatorTest::testArithmeticWithUnscopedEnumeration()
{
	// An unscoped enumeration computes as its underlying integer in either operand order.
	enum Count: int
	{
		COUNT_SIX = 6
	};
	enum Size: unsigned
	{
		SIZE_SIX = 6
	};
	const Var four(4);
	const Var unsignedFour(4u);
	const std::vector<std::pair<Var, Var>> results{
		{COUNT_SIX + four, 6 + four}, {four + COUNT_SIX, four + 6},
		{COUNT_SIX - four, 6 - four}, {four - COUNT_SIX, four - 6},
		{COUNT_SIX * four, 6 * four}, {four * COUNT_SIX, four * 6},
		{COUNT_SIX / four, 6 / four}, {four / COUNT_SIX, four / 6},
		{COUNT_SIX % four, 6 % four}, {four % COUNT_SIX, four % 6},
		{Var(COUNT_SIX) + four, Var(6) + four}, {four - Var(COUNT_SIX), four - Var(6)},
		{SIZE_SIX + unsignedFour, 6u + unsignedFour}, {unsignedFour + SIZE_SIX, unsignedFour + 6u},
		{SIZE_SIX - unsignedFour, 6u - unsignedFour},
		{SIZE_SIX * unsignedFour, 6u * unsignedFour}, {unsignedFour * SIZE_SIX, unsignedFour * 6u},
		{SIZE_SIX / unsignedFour, 6u / unsignedFour}, {unsignedFour / SIZE_SIX, unsignedFour / 6u},
		{SIZE_SIX % unsignedFour, 6u % unsignedFour}, {unsignedFour % SIZE_SIX, unsignedFour % 6u},
		{Var(SIZE_SIX) * unsignedFour, Var(6u) * unsignedFour}, {SIZE_SIX - four, 6u - four}
	};
	for (const auto& [result, expected]: results)
	{
		assertTrue (result.type() == expected.type());
		assertTrue (result == expected);
	}
	assertTrue ((COUNT_SIX - four).type() == typeid(int));
	assertTrue (four - COUNT_SIX == -2);
	assertTrue ((SIZE_SIX - unsignedFour).type() == typeid(unsigned));
	assertTrue (SIZE_SIX - unsignedFour == 2);
	const Var belowZero = unsignedFour - SIZE_SIX;
	assertTrue (belowZero.type() == typeid(Poco::Int64));
	assertTrue (belowZero == -2);

	assertTrue (Var(COUNT_SIX) == COUNT_SIX);
	assertTrue (COUNT_SIX == Var(6));
	assertTrue (COUNT_SIX != four);
	assertTrue (four < COUNT_SIX);
	assertTrue (COUNT_SIX > four);
	assertTrue (SIZE_SIX == Var(6u));

	// The enumerator drives also through its underlying integer.
	assertTrue (throws<SyntaxException>([] { return Var(std::string("a")) + COUNT_SIX; }));
	Var counted(COUNT_SIX);
	counted += "s";
	assertTrue (counted.type() == typeid(std::string));
	assertTrue (counted == "6s");
}


void VarOperatorTest::testArithmeticWithScopedEnumeration()
{
	// A scoped enumeration is not an arithmetic operand, as in C++, but a Var holding one
	// computes with its underlying integer.
	enum class Mode
	{
		READ,
		WRITE
	};
	enum Count: int
	{
		COUNT_SIX = 6
	};
	assertFalse (HasArithmeticWithVar<Mode>);
	assertFalse (HasArithmeticWithVar<Number>);
	assertTrue (HasArithmeticWithVar<Count>);
	assertTrue (HasArithmeticWithVar<int>);
	assertTrue (IsComparableWithVar<Mode>);

	const Var mode(Mode::WRITE);
	const Var sum = mode + 1;
	assertTrue (sum.type() == typeid(int));
	assertTrue (sum == 2);
	assertTrue (1 + mode == 2);
	assertTrue (mode - Var(2) == -1);
	assertTrue (Var(2) % mode == 0);
	assertTrue (COUNT_SIX * mode == 6);
	const Var small(Number::SMALL);
	assertTrue (small / 2 == 16);

	assertTrue (mode == Mode::WRITE);
	assertTrue (Mode::WRITE == mode);
}


void VarOperatorTest::testCharIsANumberInOperators()
{
	const Var letter('a');
	assertTrue (letter.isNumeric());
	assertTrue (letter.isInteger());
	assertTrue (!letter.isSigned());
	assertTrue (!letter.isString());
	assertTrue (letter.convert<int>() == 97);
	assertTrue (letter.convert<std::string>() == "a");

	assertTrue (letter == 97);
	assertTrue (Var(97) == letter);
	assertTrue (letter < Var(100));
	assertTrue (Var('a') < Var('b'));
	// The bytes are unsigned on every platform.
	assertTrue (Var(static_cast<char>(200)) == 200);
	assertFalse (Var(static_cast<char>(200)) < 'a');
	assertTrue (Var('\xff') > Var('a'));
	assertTrue (Var('\xff') > 'a');

	// A string operand converts the char to a one-character string, a char operand
	// converts a string to its first character.
	assertTrue (letter == 'a');
	assertTrue (letter == "a");
	assertTrue ("a" == letter);
	assertTrue (Var(std::string("a")) == 'a');
	assertTrue (Var(std::string("abc")) == 'a');
	assertFalse (Var(std::string("97")) == 'a');
	assertTrue (Var(std::string("\xff")) > 'a');

	// A char promotes to int, as in C++, with the value of the unsigned byte.
	const Var sum = Var('a') + 1;
	assertTrue (sum.type() == typeid(int));
	assertTrue (sum == 98);
	const Var letters = Var('a') + Var('b');
	assertTrue (letters.type() == typeid(int));
	assertTrue (letters == 195);
	assertTrue (Var(static_cast<char>(200)) + Var(1) == 201);
	const Var difference = Var('a') - 'b';
	assertTrue (difference.type() == typeid(int));
	assertTrue (difference == -1);
	assertTrue (Var(1) * 'a' == 97);
	Var counter('a');
	counter += 1;
	++counter;
	assertTrue (counter.type() == typeid(int));
	assertTrue (counter == 99);
	Var lastByte('\xff');
	++lastByte;
	assertTrue (lastByte == 256);
	Var zero(static_cast<char>(0));
	zero -= 1;
	assertTrue (zero.type() == typeid(int));
	assertTrue (zero == -1);
	char builtin = 'a';
	builtin += Var(2);
	assertTrue (builtin == 'c');
	assertTrue (IsCompoundAssignableFromVar<char>);
	assertTrue (IsCompoundAssignableFromVar<signed char>);
	assertTrue (IsCompoundAssignableFromVar<unsigned char>);

	assertTrue (Var(std::string("abc")) + Var('!') == "abc!");
	assertTrue (Var('a') + "bc" == "abc");
	assertTrue ("x" + Var('a') == "xa");
	assertTrue (throws<SyntaxException>([] { return Var(std::string("a")) + 'b'; }));
	assertTrue (throws<SyntaxException>([] { return 'x' + Var(std::string("a")); }));

	// Of two Vars, a char is a number.
	assertTrue (letter == Var(std::string("97")));
	assertTrue (letter != Var(std::string("a")));

	assertEqual ("\"a\"", Var::toString(letter));
	assertEqual ("\"\\\"\"", Var::toString(Var('"')));
	assertEqual ("[ \"a\" ]", Var::toString(std::vector<Var>{letter}));
}


void VarOperatorTest::testCompoundAssignmentAssignsResult()
{
	Var number = 5;
	number += 1;
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 6);
	number *= 1.5;
	assertTrue (number.type() == typeid(double));
	assertTrue (number == 9.0);
	Var other = 5;
	other *= 1.5;
	assertTrue (other.type() == typeid(double));
	assertTrue (other == 7.5);
	other = 5;
	other *= 2.0;
	assertTrue (other.type() == typeid(double));
	assertTrue (other == 10.0);
	other = 5;
	other *= Var(static_cast<Poco::UInt64>(3));
	assertTrue (other.type() == typeid(Poco::UInt64));
	assertTrue (other == 15);
	Var unsignedZero = static_cast<Poco::UInt32>(0);
	unsignedZero -= 1;
	assertTrue (unsignedZero.type() == typeid(Poco::Int64));
	assertTrue (unsignedZero == -1);
	Var letter = 'a';
	letter += 1;
	assertTrue (letter.type() == typeid(int));
	assertTrue (letter == 98);
	Var single = 1.5f;
	single += 1;
	assertTrue (single.type() == typeid(float));
	assertTrue (single == 2.5f);
	Var real = 1.0;
	real += 1.5L;
	assertTrue (real.type() == typeid(long double));
	assertTrue (real == 2.5L);

	// An enumeration of either kind computes as its underlying integer promoted, as in C++.
	enum Level: Poco::Int8
	{
		LEVEL_HIGH = 127
	};
	enum class Shade
	{
		RED,
		GREEN,
		BLUE
	};
	enum Plain
	{
		PLAIN_ZERO,
		PLAIN_ONE
	};
	Var level = LEVEL_HIGH;
	++level;
	assertTrue (level.type() == typeid(int));
	assertTrue (level == 128);
	Var shade = Shade::BLUE;
	++shade;
	assertTrue (shade.type() == typeid(int));
	assertTrue (shade == 3);
	Var plain = PLAIN_ZERO;
	--plain;
	assertTrue (plain.type() == typeid(decltype(+PLAIN_ZERO)));
	assertTrue (plain == -1);

	// A failure leaves the Var unchanged.
	Var top = std::numeric_limits<Poco::UInt64>::max();
	assertTrue (throws<RangeException>([&top] { return top *= 2; }));
	assertTrue (top.type() == typeid(Poco::UInt64));
	assertTrue (top == std::numeric_limits<Poco::UInt64>::max());
	Var text = std::string("ab");
	text += "c";
	assertTrue (text.type() == typeid(std::string));
	assertTrue (text == "abc");
	assertTrue (throws<InvalidArgumentException>([&text] { return text -= "c"; }));
	assertTrue (throws<SyntaxException>([&text] { return text += 1; }));
	assertTrue (text == "abc");
	Var unchanged = 5;
	assertTrue (throws<SyntaxException>([&unchanged] { return unchanged += Var("x"); }));
	assertTrue (unchanged.type() == typeid(int));
	assertTrue (unchanged == 5);

	Var empty;
	assertTrue (throws<InvalidAccessException>([&empty] { return empty += 1; }));
	assertTrue (empty.isEmpty());
}


void VarOperatorTest::testComparisonConvertsOtherOperand()
{
	constexpr std::partial_ordering LESS = std::partial_ordering::less;
	constexpr std::partial_ordering EQUIVALENT = std::partial_ordering::equivalent;
	constexpr std::partial_ordering GREATER = std::partial_ordering::greater;
	constexpr std::partial_ordering UNORDERED = std::partial_ordering::unordered;

	assertTrue (comparesAs(Var("3"), 3, EQUIVALENT));
	assertTrue (comparesAs(3, Var("3"), EQUIVALENT));
	assertTrue (comparesAs(Var(3), "3", EQUIVALENT));
	assertTrue (comparesAs(Var("abc"), 3, UNORDERED));
	assertTrue (comparesAs(Var(true), 1, EQUIVALENT));
	assertTrue (comparesAs(Var(1), true, EQUIVALENT));
	assertTrue (comparesAs(Var(2), true, EQUIVALENT));
	assertTrue (comparesAs(Var(2.5), 2, GREATER));
	assertTrue (comparesAs(Var("2"), 10, LESS));
	assertTrue (comparesAs(Var(), 1, UNORDERED));

	assertTrue (Var("yes") == true);
	assertTrue (Var(0.0) == false);
	assertTrue (Var(true) == "true");

	assertTrue (Var("0.1") == 0.1f);
	assertTrue (Var(0.1) == 0.1f);

	assertTrue (comparesAs(Var("300"), static_cast<Poco::Int8>(44), GREATER));
	assertTrue (Var("7") == static_cast<Poco::UInt8>(7));
	assertTrue (Var("1.5") == 1.5);
	assertTrue (Var("1.5") == 1.5L);

	// A UTF16String converts as a string.
	const Var utf16(UTF16String(1, u'3'));
	assertTrue (comparesAs(utf16, 3, EQUIVALENT));
	assertTrue (comparesAs(utf16, 10, LESS));
	assertTrue (comparesAs(utf16, "10", GREATER));

	const DateTime epoch(1970, 1, 1);
	// A driving integer converts a time value to microseconds since the epoch.
	assertTrue (Var(epoch) == 0);
	assertTrue (0 == Var(epoch));

	const UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	assertTrue (Var(std::string("F81D4FAE-7DEC-11D0-A765-00A0C91E6BF6")) == uuid);
	assertTrue (Var(uuid) < "f81d4fae-7dec-11d0-a765-00a0c91e6bf7");

	// A conversion that fails leaves the operands unordered.
	const Var text(std::string("abc"));
	assertTrue (comparesAs(3, text, UNORDERED));
	assertTrue (comparesAs(Var("3.5"), 3, UNORDERED));
	assertTrue (comparesAs(Var("-1"), 5u, UNORDERED));
	assertTrue (comparesAs(text, uuid, UNORDERED));
	assertTrue (comparesAs(text, epoch, UNORDERED));
}


void VarOperatorTest::testOrderOfNumericStrings()
{
	constexpr double INF = std::numeric_limits<double>::infinity();
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();

	// A string that is the text of a number is that number.
	assertTrue (Var("3") == Var(3));
	assertTrue (Var(3) == Var("3"));
	assertTrue (Var("2") < Var(10));
	assertFalse (Var("10") < Var(9));
	assertTrue (Var(9) < Var("10"));
	assertFalse (Var("10") < Var("9"));
	assertTrue (Var(1e20) == Var("1e+20"));
	assertTrue (Var("18446744073709551615") == Var(std::numeric_limits<Poco::UInt64>::max()));
	assertTrue (Var("-9223372036854775808") == Var(std::numeric_limits<Poco::Int64>::min()));
	assertTrue (Var("inf") == Var(INF));
	assertTrue (Var("-inf") == Var(-INF));
	assertTrue (Var(NAN_VALUE) == Var(NAN_VALUE));
	assertTrue (Var(NAN_VALUE) == Var("nan"));
	assertTrue (Var(UTF16String(1, u'3')) == Var(3));

	// Numbers of different types compare by value, not by their texts.
	assertTrue (Var(static_cast<Poco::Int64>(10000000000000000)) == Var(1e16));
	assertTrue (Var("10000000000000000") == Var(1e16));
	if constexpr (std::numeric_limits<long double>::digits > std::numeric_limits<double>::digits)
		assertTrue (Var(0.1L) != Var("0.1"));

	// A float is the double of its text, as a Var gives it.
	assertTrue (Var(0.1f) == Var(0.1));
	assertTrue (Var(1.5e-7f) == Var(1.5e-7));
	assertTrue (Var(2.5e-9f) == Var(2.5e-9));
	for (const float value: {1e7f, 1.5e7f, 1e-7f, 1.5e-7f, 2.5e-9f})
		assertTrue (Var(value) == Var(Var(value).toString()));

	assertTrue (Var(true) == Var("true"));
	assertTrue (Var(false) == Var("false"));
	assertTrue (Var(true) != Var(1));
	assertTrue (Var('a') == Var(97));
	assertTrue (Var('a') != Var("a"));

	// Any other text is a string, which follows every number.
	for (const std::string text: {"03", "3.0", " 3", "3 ", "-0", "+3", "-nan", "1,000", ".5", "1e7", "Inf",
		"18446744073709551616"})
	{
		if (!(Var(text) > Var(NAN_VALUE))) failmsg("\"" + text + "\" is not a string");
	}
	assertTrue (Var("03") != Var(3));
	assertTrue (Var(3) != Var("03"));
	assertTrue (Var(3.0) != Var("3.0"));
}


void VarOperatorTest::testOrderOfDecimalTexts()
{
	constexpr double INF = std::numeric_limits<double>::infinity();
	const Var nan(std::numeric_limits<double>::quiet_NaN());
	const auto numberOf = [](const std::string& text)
		{
			if (text.find('.') == std::string::npos) return Var(Poco::NumberParser::parse64(text));
			return Var(strToDouble(text.c_str()));
		};
	const auto quoted = [](const std::string& text) { return "\"" + text + "\""; };
	std::vector<std::string> errors;

	// Texts of integers and decimals compare as their numbers, and two different texts are different numbers.
	const std::vector<std::string> decimals{"0", "5", "-5", "10", "9", "-10", "-9", "0.5", "-0.5", "0.25", "0.05",
		"1.5", "1.25", "1.52", "12.5", "12", "123", "-1.5", "-1.25", "-12.5", "999999999999999999",
		"-999999999999999999", "100000000000000000", "123456789.012345", "0.00000000000001", "99999999999999.9"};
	for (const std::string& left: decimals)
	{
		const Var leftNumber = numberOf(left);
		if (!comparesAs(Var(left), leftNumber, std::partial_ordering::equivalent))
			errors.push_back(quoted(left) + " differs from its number");
		for (const std::string& right: decimals)
		{
			const Var rightNumber = numberOf(right);
			const std::weak_ordering order = leftNumber <=> rightNumber;
			if ((left == right) != std::is_eq(order) || !comparesAs(Var(left), Var(right), order) ||
				!comparesAs(Var(left), rightNumber, order))
			{
				errors.push_back(quoted(left) + " compared with " + quoted(right));
			}
		}
	}

	// Texts of numbers with more digits or an exponent, and of non-finite numbers, compare as their numbers.
	struct NumberText
	{
		std::string text;
		Var number;
		std::string lessText;
		std::string greaterText;
	};
	const std::vector<NumberText> numberTexts{
		{"1000000000000000000", Var(static_cast<Poco::Int64>(1000000000000000000)), "999999999999999999", ""},
		{"9223372036854775807", Var(std::numeric_limits<Poco::Int64>::max()), "999999999999999999", ""},
		{"18446744073709551615", Var(std::numeric_limits<Poco::UInt64>::max()), "999999999999999999", ""},
		{"0.000000000000001", Var(1e-15), "0", "0.00000000000001"},
		{"1234567890.123456", Var(1234567890.123456), "1234567890.12345", "1234567890.12346"},
		{"1e+20", Var(1e20), "999999999999999999", ""},
		{"1.5e-20", Var(1.5e-20), "0", "0.00000000000001"},
		{"nan", nan, "999999999999999999", ""},
		{"inf", Var(INF), "999999999999999999", ""},
		{"-inf", Var(-INF), "", "-999999999999999999"}};
	for (const NumberText& numberText: numberTexts)
	{
		const Var text(numberText.text);
		if (!comparesAs(text, numberText.number, std::partial_ordering::equivalent) ||
			!comparesAs(numberText.number, text, std::partial_ordering::equivalent))
		{
			errors.push_back(quoted(numberText.text) + " differs from its number");
		}
		if (!numberText.lessText.empty() &&
			(!comparesAs(text, Var(numberText.lessText), std::partial_ordering::greater) ||
			!comparesAs(Var(numberText.lessText), text, std::partial_ordering::less)))
		{
			errors.push_back(quoted(numberText.text) + " compared with " + quoted(numberText.lessText));
		}
		if (!numberText.greaterText.empty() &&
			(!comparesAs(text, Var(numberText.greaterText), std::partial_ordering::less) ||
			!comparesAs(Var(numberText.greaterText), text, std::partial_ordering::greater)))
		{
			errors.push_back(quoted(numberText.text) + " compared with " + quoted(numberText.greaterText));
		}
	}

	// Texts that have the form of a number but are not the text of one are strings: they follow every number and
	// equal only themselves.
	for (const std::string text: {"-0", "007", "1.50", "1.0", "01.5", "1.", ".5", "+5"})
	{
		if (!comparesAs(Var(text), nan, std::partial_ordering::greater) ||
			!comparesAs(Var(text), Var(text), std::partial_ordering::equivalent))
		{
			errors.push_back(quoted(text) + " is not a string");
		}
		for (const std::string& decimal: decimals)
		{
			if (!comparesAs(Var(text), Var(decimal), std::partial_ordering::greater) ||
				!comparesAs(Var(decimal), Var(text), std::partial_ordering::less))
			{
				errors.push_back(quoted(text) + " compared with " + quoted(decimal));
			}
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons differ, the first: " + errors.front());
}


void VarOperatorTest::testOrderOfKinds()
{
	const DateTime epoch(1970, 1, 1);
	const UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	// Empty, bool, number, string, date and time, other; each value is less than the next one.
	const std::vector<Var> ascending{Var(), Var(false), Var(true), Var(0), Var(UTF16String(1, u'3')), Var("9"),
		Var(10), Var(""), Var("abc"), Var(epoch), Var(DateTime(2026, 1, 1)), Var(uuid)};
	std::vector<std::string> errors;
	for (std::size_t i = 0; i < ascending.size(); ++i)
	{
		for (std::size_t j = 0; j < ascending.size(); ++j)
		{
			if (!comparesAs(ascending[i], ascending[j], i <=> j))
				errors.push_back(describe(ascending[i], "compared with", ascending[j]) + " " + std::to_string(j));
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons differ, the first: " + errors.front());

	// Values of different kinds are not equal, also where one converts to the other.
	assertTrue (Var(epoch) == Var(Timestamp(0)));
	assertTrue (Var(epoch) != Var(static_cast<Poco::Int64>(0)));
	assertTrue (Var(epoch) != Var(Var(epoch).toString()));
	assertTrue (Var(uuid) != Var(uuid.toString()));
	assertTrue (Var(std::vector<Var>{1, 2}) == Var(std::vector<Var>{1, 2}));
	assertTrue (Var(std::vector<Var>{1, 2}) != Var(std::vector<Var>{1, 3}));

	// A date and time and a value of another kind compare without a conversion.
	const Var other(std::vector<Var>{1, 2});
	assertTrue (Var(epoch) != other);
	std::vector<Var> values{other, Var(epoch), Var(1)};
	std::ranges::sort(values);
	assertTrue (values[0] == Var(1));
	assertTrue (values[1] == Var(epoch));
	assertTrue (values[2] == other);
}


void VarOperatorTest::testOrderAsSetAndMapKey()
{
	const std::set<Var> values{Var(3), Var("3"), Var("10"), Var(9), Var("abc"), Var(10), Var("9")};
	std::vector<std::string> texts;
	for (const Var& value: values) texts.push_back(value.toString());
	assertTrue (texts == std::vector<std::string>({"3", "9", "10", "abc"}));
	assertTrue (std::next(values.begin(), 2)->type() == typeid(std::string));

	std::map<Var, int> counts;
	++counts[Var(1)];
	++counts[Var(1.0)];
	++counts[Var("1")];
	++counts[Var(true)];
	++counts[Var("true")];
	++counts[Var()];
	assertTrue (counts.size() == 3);
	assertEqual (3, counts[Var(static_cast<Poco::UInt8>(1))]);
	assertEqual (2, counts[Var(true)]);
	assertTrue (counts.begin()->first.isEmpty());
}


void VarOperatorTest::testOrderIsStrictWeakForRandomValues()
{
	constexpr unsigned SEED = 20261211;
	constexpr int ROUNDS = 24;
	constexpr double INF = std::numeric_limits<double>::infinity();
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
	std::mt19937 generator(SEED);
	std::uniform_int_distribution<int> distribution(-12, 12);

	std::vector<Var> values{Var(), Var(false), Var(true), Var("true"), Var("false"), Var(INF), Var(-INF), Var("inf"),
		Var("-inf"), Var(NAN_VALUE), Var(std::numeric_limits<float>::quiet_NaN()), Var("nan"), Var("-nan"), Var(1e7),
		Var(1e7f), Var("1e+7"), Var("1e7"), Var(0.1L), Var(std::numeric_limits<Poco::UInt64>::max()),
		Var("18446744073709551615"), Var("18446744073709551616"), Var(std::numeric_limits<Poco::Int64>::min()), Var(""),
		Var("abc"), Var("z"), Var(DateTime(2026, 1, 1)), Var(Timestamp(0)),
		Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf6"))};
	for (int round = 0; round < ROUNDS; ++round)
	{
		const int integer = distribution(generator);
		values.emplace_back(static_cast<char>('0' + std::abs(integer) % 10));
		for (const Var& value: {Var(integer), Var(integer / 4.0), Var(static_cast<float>(integer) / 10)})
		{
			const std::string text = value.toString();
			const std::array<std::string, 3> nearMisses{"0" + text, text + ".0", " " + text};
			values.push_back(value);
			values.emplace_back(text);
			values.emplace_back(nearMisses[round % 3]);
		}
	}

	// The order of each pair, as -1, 0 or 1, from operator <=>, checked against the other operators.
	const std::size_t count = values.size();
	std::vector<int> orders(count * count);
	std::vector<std::string> errors;
	for (std::size_t i = 0; i < count; ++i)
	{
		for (std::size_t j = 0; j < count; ++j)
		{
			const std::weak_ordering order = values[i] <=> values[j];
			orders[i * count + j] = std::is_lt(order) ? -1 : (std::is_gt(order) ? 1 : 0);
			if ((values[i] < values[j]) != std::is_lt(order) || (values[i] == values[j]) != std::is_eq(order))
				errors.push_back(describe(values[i], "differs in the operators from", values[j]));
		}
	}

	// Irreflexive, asymmetric, transitive, and equivalence is transitive.
	const auto orderOf = [&orders, count](std::size_t i, std::size_t j) { return orders[i * count + j]; };
	for (std::size_t i = 0; i < count; ++i)
	{
		if (orderOf(i, i) != 0) errors.push_back(describe(values[i], "is not equivalent to", values[i]));
		for (std::size_t j = 0; j < count; ++j)
		{
			if (orderOf(i, j) != -orderOf(j, i)) errors.push_back(describe(values[i], "is not asymmetric with", values[j]));
			if (orderOf(i, j) > 0) continue;
			for (std::size_t k = 0; k < count; ++k)
			{
				if (orderOf(j, k) > 0) continue;
				if (orderOf(i, k) != std::min(orderOf(i, j), orderOf(j, k)))
					errors.push_back(describe(values[i], "is not transitive with", values[j]) + " and " + values[k].typeName());
			}
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons are not a strict weak order, the first: " + errors.front());

	std::vector<Var> shuffled(values);
	std::ranges::shuffle(shuffled, generator);
	std::ranges::sort(shuffled);
	assertTrue (std::ranges::is_sorted(shuffled));
	const std::set<Var> keys(shuffled.begin(), shuffled.end());
	assertTrue (std::ranges::adjacent_find(keys, std::ranges::greater_equal()) == keys.end());
	const auto distinct = std::ranges::unique(shuffled);
	assertEqual (static_cast<std::size_t>(distinct.begin() - shuffled.begin()), keys.size());
}


void VarOperatorTest::testStringOperandConcatenates()
{
	const auto assigned = [](Var left, const auto& right) { return left += right; };
	const UTF16String utf16(1, u'3');
	const std::vector<std::pair<Var, std::string>> results{
		{"n=" + Var(5), "n=5"}, {Var(5) + "s", "5s"}, {Var("n=") + Var(1.5), "n=1.5"},
		{Var("a") + Var(true), "atrue"}, {Var(utf16) + Var(5), "35"},
		{assigned(Var(5), "3"), "53"}, {assigned(Var("n="), Var(5)), "n=5"}
	};
	for (const auto& [result, expected]: results)
	{
		assertTrue (result.type() == typeid(std::string));
		assertEqual (expected, result.extract<std::string>());
	}

	assertTrue (throws<InvalidAccessException>([] { return Var("a") + Var(); }));
	assertTrue (throws<InvalidAccessException>([] { return Var() + "a"; }));
	assertTrue (throws<InvalidArgumentException>([] { return Var("3") - Var(1); }));
	assertTrue (throws<InvalidArgumentException>([] { return Var("3") * Var(2); }));
}


void VarOperatorTest::testNumberParsesStringOperand()
{
	const UTF16String utf16(1, u'3');
	int builtin = 1;
	builtin += Var("3");
	assertEqual (4, builtin);
	const std::vector<std::pair<Var, Var>> results{
		{Var(5) + Var("3"), static_cast<Poco::Int64>(8)}, {Var("3") + 5, static_cast<Poco::Int64>(8)},
		{5 + Var("3"), static_cast<Poco::Int64>(8)},
		{Var("3") * 2, static_cast<Poco::Int64>(6)}, {Var("3") - 1, static_cast<Poco::Int64>(2)},
		{Var(5) + Var(utf16), static_cast<Poco::Int64>(8)},
		{Var(static_cast<Poco::UInt64>(1)) + Var("18446744073709551614"), std::numeric_limits<Poco::UInt64>::max()},
		{Var(5) + Var("3.5"), 8.5}, {Var(1) + Var("1,000"), static_cast<Poco::Int64>(1001)},
		{Var(true) + Var("2"), static_cast<Poco::Int64>(3)},
		{Var("inf") + 1, std::numeric_limits<double>::infinity()},
		{1.0 + Var("inf"), std::numeric_limits<double>::infinity()},
		{Var(1) - Var("-inf"), std::numeric_limits<double>::infinity()}
	};
	for (const auto& [result, expected]: results)
	{
		assertTrue (result.type() == expected.type());
		assertTrue (result == expected);
	}

	assertTrue (throws<SyntaxException>([] { return Var("abc") + 5; }));
	assertTrue (throws<SyntaxException>([] { return Var(5) + Var("abc"); }));
	assertTrue (throws<SyntaxException>([] { return Var("a") + true; }));
	assertTrue (std::isnan((Var("nan") * 2).extract<double>()));
	assertTrue (Var("nan") == std::nan(""));
	assertTrue (throws<SyntaxException>([] { return Var("-nan") + 1; }));
}


void VarOperatorTest::testResultHasTypeOfCpp()
{
	const std::vector<std::pair<Var, Var>> results{
		{Var(5) + Var(3), 8}, {Var(static_cast<Poco::Int8>(100)) + Var(static_cast<Poco::Int8>(100)), 200},
		{Var(1.5f) + 1, 2.5f},
		{Var(static_cast<Poco::UInt32>(3)) + Var(static_cast<Poco::UInt32>(2)), 5u}, {Var(true) + Var(true), 2},
		{Var(true) + 1, 2},
		{Var(false) - Var(true), -1}, {Var('a') + 1, 98}, {Var(1) + 2.5, 3.5}, {Var(7) / Var(2), 3},
		{Var(static_cast<Poco::Int16>(7)) * Var(static_cast<Poco::UInt16>(3)), 21},
		{Var(static_cast<Poco::UInt64>(7)) / 2, static_cast<Poco::UInt64>(3)},
		{Var(16777217) + 1.0f, 16777216.0f}, {Var(1.5f) * Var(2.0), 3.0}, {Var(1.5f) + Var(1), 2.5f},
		{Var(1) + Var(1.5L), 2.5L}
	};
	for (const auto& [result, expected]: results)
	{
		assertTrue (result.type() == expected.type());
		assertTrue (result == expected);
	}
}


void VarOperatorTest::testIntegerResultHasExactValue()
{
	static constexpr Poco::Int64 MIN = std::numeric_limits<Poco::Int64>::min();
	static constexpr Poco::UInt64 UMAX = std::numeric_limits<Poco::UInt64>::max();

	const std::vector<std::pair<Var, Var>> results{
		{Var(static_cast<Poco::UInt32>(1)) - Var(static_cast<Poco::UInt32>(2)), static_cast<Poco::Int64>(-1)},
		{Var(~static_cast<Poco::UInt64>(0)) / Var(2), static_cast<Poco::UInt64>(9223372036854775807ULL)},
		{Var(MIN) / Var(-1), static_cast<Poco::UInt64>(1) << 63}, {Var(MIN) % Var(-1), static_cast<Poco::Int64>(0)},
		{Var(static_cast<Poco::Int64>(-7)) / Var(static_cast<Poco::UInt64>(2)), static_cast<Poco::Int64>(-3)},
		{Var(static_cast<Poco::Int64>(-7)) % Var(static_cast<Poco::UInt64>(2)), static_cast<Poco::Int64>(-1)},
		{Var(UMAX) % Var(-3), static_cast<Poco::UInt64>(0)},
		{Var(65536) * Var(65536), static_cast<Poco::Int64>(1) << 32},
		{Var(std::numeric_limits<int>::max()) + Var(1), static_cast<Poco::Int64>(1) << 31},
		{Var(static_cast<Poco::UInt32>(65536)) * Var(static_cast<Poco::UInt32>(65536)),
			static_cast<Poco::UInt64>(1) << 32}
	};
	for (const auto& [result, expected]: results)
	{
		assertTrue (result.type() == expected.type());
		assertTrue (result == expected);
	}
	assertTrue (throws<RangeException>([] { return Var(UMAX) / Var(-1); }));
	assertTrue (throws<RangeException>([] { return Var(MIN) - Var(UMAX); }));
}


void VarOperatorTest::testOtherValueOperand()
{
	// A number driving converts a time value to its microseconds since the epoch.
	const std::vector<std::pair<Var, Var>> results{
		{Var(1) + Var(Timestamp(1000000)), static_cast<Poco::Int64>(1000001)},
		{Var(Timestamp(1000000)) + 1, static_cast<Poco::Int64>(1000001)}
	};
	for (const auto& [result, expected]: results)
	{
		assertTrue (result.type() == expected.type());
		assertTrue (result == expected);
	}

	Poco::DynamicStruct structure;
	structure["a"] = 1;
	assertTrue (throws<BadCastException>([&structure] { return Var(structure) + 1; }));
	assertTrue (throws<BadCastException>([&structure] { return Var(1) + Var(structure); }));
	assertTrue (throws<BadCastException>([] { return Var(0.5) + Var(Timestamp(1000000)); }));
	assertTrue (throws<InvalidArgumentException>([] { return Var(Timestamp(1000000)) + Var(1); }));
	assertTrue (throws<InvalidArgumentException>([] { return Var(DateTime(2026, 12, 11)) + Var(1); }));
	assertTrue (throws<InvalidAccessException>([] { return Var() + 1; }));
	assertTrue (throws<InvalidAccessException>([] { return Var(1) + Var(); }));
}


void VarOperatorTest::testArithmeticWithValueOperand()
{
	// A value other than a number, an enumeration or a string computes with the operation of its
	// type in C++ on the converted Var, and is not an operand where C++ does not define it.
	static_assert(IsSubtractableFromVar<Timestamp>);
	static_assert(IsSubtractableFromVar<DateTime>);
	static_assert(!IsSubtractableFromVar<std::vector<Var>>);
	static_assert(!IsAddableToVar<Timestamp>);
	static_assert(!IsMultipliableWithVar<UUID>);
	static_assert(!IsAddAssignableToVar<Timestamp>);

	const Var difference = Var(Timestamp(2000000)) - Timestamp(500000);
	assertTrue (difference.type() == typeid(Poco::Int64));
	assertTrue (difference == static_cast<Poco::Int64>(1500000));

	const Var span = Var(DateTime(2026, 1, 2)) - DateTime(2026, 1, 1);
	assertTrue (span.extract<Timespan>() == Timespan(1, 0, 0, 0, 0));
	const Var parsedSpan = Var("2026-01-02T00:00:00Z") - DateTime(2026, 1, 1);
	assertTrue (parsedSpan.extract<Timespan>() == Timespan(1, 0, 0, 0, 0));

	Var time = Timestamp(2000000);
	time -= Timestamp(500000);
	assertTrue (time.type() == typeid(Poco::Int64));
	assertTrue (time == static_cast<Poco::Int64>(1500000));
}


void VarOperatorTest::testValueOperandNeedsConversionAndOperation()
{
	// A value other than a number, an enumeration or a string is an operand only if the Var
	// converts to its type and C++ defines the operation for its type.
	static_assert(!IsAddableToVar<Timespan>);
	static_assert(!IsSubtractableFromVar<Timespan>);
	static_assert(!IsMultipliableWithVar<Timespan>);
	static_assert(!IsAddAssignableToVar<Timespan>);
	static_assert(IsSubtractableFromVar<LocalDateTime>);
	static_assert(!IsAddableToVar<UUID>);
	static_assert(!IsAddableToVar<std::vector<Var>>);
	static_assert(!IsAddableToVar<DynamicStruct>);
	static_assert(!IsAddableToVar<SharedPtr<int>>);
	static_assert(IsAddableToVar<UTF16String>);
	static_assert(!IsSubtractableFromVar<UTF16String>);
	static_assert(IsAddableToVar<std::string>);
	static_assert(IsAddableToVar<char[2]>);

	const Var localSpan = Var(LocalDateTime(2026, 1, 2)) - LocalDateTime(2026, 1, 1);
	assertTrue (localSpan.extract<Timespan>() == Timespan(1, 0, 0, 0, 0));

	const Var utf16 = Var(5) + UTF16String(1, u'3');
	assertTrue (utf16.type() == typeid(UTF16String));
	assertEqual ("53", utf16.convert<std::string>());

	const Var text = Var(5) + std::string("3");
	assertTrue (text.type() == typeid(std::string));
	assertEqual ("53", text.extract<std::string>());
	const Var literal = Var(5) + "3";
	assertTrue (literal.type() == typeid(std::string));
	assertEqual ("53", literal.extract<std::string>());
}


void VarOperatorTest::testFloatComparesAsDoubleOfItsTextWithValue()
{
	// Comparison with a number that is not a Var gives what comparison with a Var holding it gives.
	assertTrue (Var(0.1) == 0.1f);
	assertTrue (0.1f == Var(0.1));
	assertTrue (Var(0.1f) == 0.1);
	assertTrue (0.1 == Var(0.1f));
	assertTrue (Var(0.3f) == 0.3);
	assertTrue (Var(0.1f) == 0.1f);
	assertTrue (Var("0.1") == 0.1f);
	assertFalse (Var(0.1) < 0.1f);
	assertFalse (0.1f < Var(0.1));
	assertFalse (Var(0.1f) > 0.1);
	assertFalse (Var(16777217) == 16777216.0f);
	assertTrue (Var(16777217) > 16777216.0f);

	const std::vector<Var> vars{Var(0.1), Var(0.1f), Var(0.3), Var(16777217), Var(16777216.0f), Var("0.1")};
	const std::vector<float> floats{0.1f, 0.3f, 16777216.0f};
	std::vector<std::string> errors;
	for (const Var& var: vars)
	{
		for (const float value: floats)
		{
			if ((var == value) != (var == Var(value)) || (var <=> value) != (var <=> Var(value)))
				errors.push_back(describe(var, "compared with", Var(value)));
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons differ, the first: " + errors.front());
}


void VarOperatorTest::testOrderOfFloats()
{
	// Two floats compare by their values, in the order of the doubles of their texts.
	constexpr float INF = std::numeric_limits<float>::infinity();
	constexpr float NAN_VALUE = std::numeric_limits<float>::quiet_NaN();
	const std::vector<float> ascending{-INF, -3.4e38f, -1.5e7f, -0.1f, 0.0f, 1e-7f, 0.1f, 0.3f, 16777216.0f, 3.4e38f,
		INF, NAN_VALUE};
	for (const float left: ascending)
	{
		for (const float right: ascending)
		{
			const Var leftText(Var(left).toString());
			const Var rightText(Var(right).toString());
			if ((Var(left) <=> Var(right)) != (leftText <=> rightText) ||
				(Var(left) == Var(right)) != (leftText == rightText))
				failmsg(describe(Var(left), "compared with", Var(right)) + " differs from their texts");
		}
	}

	std::vector<Var> values(ascending.rbegin(), ascending.rend());
	std::ranges::sort(values);
	for (std::size_t i = 0; i < ascending.size(); ++i)
	{
		if (values[i] != Var(ascending[i]))
			failmsg("position " + std::to_string(i) + " holds " + values[i].toString());
	}
	assertTrue (Var(-0.0f) == Var(0.0f));
}


void VarOperatorTest::testOrderOfTextsThatStartLikeNumbers()
{
	const Var nan(std::numeric_limits<double>::quiet_NaN());
	const auto isString = [&nan](const char* text) { return Var(text) > nan; };

	// Texts that start like numbers but are none are strings, in the order of their bytes.
	for (const char* text: {"2026-12-13", "192.168.1.10", "123e4567-e89b-12d3-a456-426614174000", "1e", "1.", "-",
		"1-2", "00", "01", "1.50", "1e+", "1.5e", "-.5", "1e+7x", "nan1", "-nanx", "infinity", "-in"})
	{
		if (!isString(text)) failmsg(std::string("\"") + text + "\" is not a string");
	}
	assertTrue (Var("2026-12-13") < Var("2026-12-14"));
	assertTrue (Var("192.168.1.10") < Var("192.168.1.9"));
	assertTrue (Var("123e4567-e89b-12d3-a456-426614174000") < Var("123e4567-e89b-12d3-a456-426614174001"));
	assertTrue (Var("01") != Var("1"));
	assertTrue (Var("01") > Var("1"));
	assertTrue (Var("1") < Var("01"));
	assertTrue (Var("1.50") != Var(1.5));
	assertTrue (Var("1.50") > Var(1.5));

	// Texts of integers compare as their numbers.
	assertTrue (Var("10") > Var("9"));
	assertTrue (Var("9") < Var("10"));
	assertTrue (Var("10") != Var("9"));
	assertTrue (Var("123") == Var(123));
	assertTrue (Var("0") < Var("1"));
	assertTrue (Var("9999999999999999999") < Var("10000000000000000000"));
	assertTrue (Var("10000000000000000000") == Var(static_cast<Poco::UInt64>(10000000000000000000ULL)));
	assertTrue (Var("9999999999999999999") == Var(static_cast<Poco::UInt64>(9999999999999999999ULL)));
	assertTrue (Var("-5") < Var("-3"));
	assertTrue (Var("-3") < Var("0"));
	assertTrue (Var("-3") != Var("3"));
	// Beyond UInt64, a text of digits is a string.
	assertTrue (isString("18446744073709551616"));
	assertTrue (Var("18446744073709551616") > Var("18446744073709551615"));
	assertTrue (Var("9999999999999999999") < Var("18446744073709551616"));
}


void VarOperatorTest::testEqualityAgreesWithOrder()
{
	// operator == gives std::is_eq(operator <=>) for every pair, also where it takes a shortcut.
	constexpr double INF = std::numeric_limits<double>::infinity();
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
	const std::vector<Var> values{Var(std::string("b")), Var(NAN_VALUE), Var(3), Var(), Var(true),
		Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf6")), Var(2.5), Var(DateTime(2026, 1, 2)), Var(false), Var(INF),
		Var(static_cast<Poco::Int8>(-1)), Var(static_cast<Poco::UInt64>(9007199254740992)), Var(9007199254740992.0),
		Var(std::numeric_limits<float>::quiet_NaN()), Var(static_cast<Poco::Int64>(9007199254740993)),
		Var(Timestamp(0)), Var('a'),
		Var(-INF), Var(std::string()), Var(-0.0), Var(0), Var(0.0), Var(1.5L), Var(0.1), Var(0.1f), Var(0.5f),
		Var(3.0f), Var("0.1"), Var("0.5"), Var("3"), Var("03"), Var("10"), Var("9"), Var("-3"), Var("123"),
		Var("true"), Var("false"), Var("nan"), Var("-nan"), Var("inf"), Var("-inf"), Var("1e+7"), Var("1e7"),
		Var("2026-12-13"), Var("192.168.1.9"),
		Var("9999999999999999999"), Var("10000000000000000000"), Var("18446744073709551616"), Var("abc")};
	std::vector<std::string> errors;
	for (const Var& left: values)
	{
		for (const Var& right: values)
		{
			if ((left == right) != std::is_eq(left <=> right))
				errors.push_back(describe(left, "differs in == and <=> from", right));
		}
	}
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " comparisons differ, the first: " + errors.front());
}


void VarOperatorTest::testClearedAndMovedFromVarAreEmpty()
{
	// The shortcuts read the value through the type id, which must be TYPE_ID_OTHER for an empty Var.
	Var clearedNumber(5);
	clearedNumber.clear();
	Var source(5);
	const Var target = std::move(source);
	assertTrue (target == 5);
	Var assignedFrom(5);
	Var assignedTo(7);
	assignedTo = std::move(assignedFrom);
	assertTrue (assignedTo == 5);
	Var clearedString(std::string("3"));
	clearedString.clear();

	for (Var* pEmpty: {&clearedNumber, &source, &assignedFrom, &clearedString}) // NOLINT(bugprone-use-after-move)
	{
		Var& empty = *pEmpty;
		assertTrue (empty == Var());
		assertTrue (Var() == empty);
		assertTrue (empty < Var(false));
		assertTrue (empty < Var(0));
		assertTrue (empty < Var(0.5f));
		assertTrue (empty < Var("a"));
		assertFalse (empty == Var(std::string()));
		assertTrue (throws<InvalidAccessException>([&empty] { return empty + 1; }));
		assertTrue (throws<InvalidAccessException>([&empty] { return 1 + empty; }));
		assertTrue (throws<InvalidAccessException>([&empty] { return empty + Var(2); }));
		assertTrue (throws<InvalidAccessException>([&empty] { return empty += 1; }));
	}
}


void VarOperatorTest::setUp()
{
}


void VarOperatorTest::tearDown()
{
}


CppUnit::Test* VarOperatorTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("VarOperatorTest");

	CppUnit_addTest(pSuite, VarOperatorTest, testComparisonOperators);
	CppUnit_addTest(pSuite, VarOperatorTest, testArithmeticOperators);
	CppUnit_addTest(pSuite, VarOperatorTest, testOperatorReturnTypes);
	CppUnit_addTest(pSuite, VarOperatorTest, testArithmeticTable);
	CppUnit_addTest(pSuite, VarOperatorTest, testComparisonTable);
	CppUnit_addTest(pSuite, VarOperatorTest, testComparisonWithValueTable);
	CppUnit_addTest(pSuite, VarOperatorTest, testOperatorsWithBuiltinOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testArithmeticOfMixedVars);
	CppUnit_addTest(pSuite, VarOperatorTest, testIntegerArithmeticIsChecked);
	CppUnit_addTest(pSuite, VarOperatorTest, testDivisionByZero);
	CppUnit_addTest(pSuite, VarOperatorTest, testModuloOperator);
	CppUnit_addTest(pSuite, VarOperatorTest, testIncrementAndDecrement);
	CppUnit_addTest(pSuite, VarOperatorTest, testComparisonOrder);
	CppUnit_addTest(pSuite, VarOperatorTest, testSortMixedValues);
	CppUnit_addTest(pSuite, VarOperatorTest, testStandardComparators);
	CppUnit_addTest(pSuite, VarOperatorTest, testNullptrIsNotAValue);
	CppUnit_addTest(pSuite, VarOperatorTest, testNullCharPointerOperandThrows);
	CppUnit_addTest(pSuite, VarOperatorTest, testCompareStringWithStringOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testLogicalOperatorsConvertToBool);
	CppUnit_addTest(pSuite, VarOperatorTest, testCompareWithEnumerator);
	CppUnit_addTest(pSuite, VarOperatorTest, testArithmeticWithUnscopedEnumeration);
	CppUnit_addTest(pSuite, VarOperatorTest, testArithmeticWithScopedEnumeration);
	CppUnit_addTest(pSuite, VarOperatorTest, testCharIsANumberInOperators);
	CppUnit_addTest(pSuite, VarOperatorTest, testCompoundAssignmentAssignsResult);
	CppUnit_addTest(pSuite, VarOperatorTest, testComparisonConvertsOtherOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderOfNumericStrings);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderOfDecimalTexts);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderOfKinds);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderAsSetAndMapKey);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderIsStrictWeakForRandomValues);
	CppUnit_addTest(pSuite, VarOperatorTest, testStringOperandConcatenates);
	CppUnit_addTest(pSuite, VarOperatorTest, testNumberParsesStringOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testResultHasTypeOfCpp);
	CppUnit_addTest(pSuite, VarOperatorTest, testIntegerResultHasExactValue);
	CppUnit_addTest(pSuite, VarOperatorTest, testOtherValueOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testArithmeticWithValueOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testValueOperandNeedsConversionAndOperation);
	CppUnit_addTest(pSuite, VarOperatorTest, testFloatComparesAsDoubleOfItsTextWithValue);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderOfFloats);
	CppUnit_addTest(pSuite, VarOperatorTest, testOrderOfTextsThatStartLikeNumbers);
	CppUnit_addTest(pSuite, VarOperatorTest, testEqualityAgreesWithOrder);
	CppUnit_addTest(pSuite, VarOperatorTest, testClearedAndMovedFromVarAreEmpty);

	return pSuite;
}
