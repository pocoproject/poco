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
#include "Poco/UUID.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UTFString.h"
#include <cstddef>
#include <utility>
#include <type_traits>
#include <cmath>
#include <compare>
#include <algorithm>
#include <functional>
#include <limits>
#include <map>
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


[[nodiscard]] bool isNumber(OperandKind kind)
{
	return kind != OperandKind::EMPTY && kind != OperandKind::BOOLEAN && kind != OperandKind::STRING;
}


[[nodiscard]] std::partial_ordering expectedOrder(const Operand& left, const Operand& right, int number)
	/// Returns the order of left, an operand of operandsOfEveryType(6), relative to right, an operand
	/// of operandsOfEveryType(number), which converts to the type that left requires.
{
	if (left.kind == OperandKind::EMPTY || right.kind == OperandKind::EMPTY)
		return (left.kind == right.kind) ? std::partial_ordering::equivalent : std::partial_ordering::unordered;
	// Every other operand converts to true.
	if (left.kind == OperandKind::BOOLEAN) return std::partial_ordering::equivalent;
	if (left.kind == OperandKind::STRING) return std::string("6") <=> right.value.convert<std::string>();
	if (right.kind == OperandKind::BOOLEAN) return 6 <=> 1;
	// A string converts to a char as its first character.
	if (right.kind == OperandKind::STRING && left.value.type() == typeid(char)) return 6 <=> '0' + number;
	return 6 <=> number;
}


[[nodiscard]] const std::type_info& arithmeticResultType(OperandKind left, OperandKind right)
	/// Returns the type of the result of arithmetic with two numbers.
{
	if (left == OperandKind::LONG_DOUBLE || right == OperandKind::LONG_DOUBLE) return typeid(long double);
	if (left == OperandKind::FLOATING_POINT || right == OperandKind::FLOATING_POINT) return typeid(double);
	if (left == OperandKind::UNSIGNED && right == OperandKind::UNSIGNED) return typeid(Poco::UInt64);
	return typeid(Poco::Int64);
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
		{Var(-0.0), 2}, {Var(0.0), 2}, {Var(-0.0f), 2}, {Var(0.0L), 2}, {Var(0), 2}, {Var(Poco::UInt8(0)), 2},
		{Var(6), 3}, {Var(6.0), 3}, {Var(Poco::UInt64(6)), 3},
		{Var(std::numeric_limits<Poco::UInt64>::max()), 4},
		{Var(INF), 5}, {Var(std::numeric_limits<float>::infinity()), 5}, {Var(std::numeric_limits<long double>::infinity()), 5},
		{Var(NAN_VALUE), 6}, {Var(-NAN_VALUE), 6}, {Var(std::numeric_limits<float>::quiet_NaN()), 6},
		{Var(std::numeric_limits<double>::signaling_NaN()), 6}, {Var(std::numeric_limits<long double>::quiet_NaN()), 6}
	};
}


template <typename T>
concept CompoundAssignableFromVar = requires (T& left, const Var& right) { left += right; };
	/// True if a T is a left operand of += with a Var right operand.


template <typename T>
concept ComparableWithNullptr = requires (const T& value) { value == nullptr; } ||
	requires (const T& value) { nullptr == value; } || requires (const T& value) { value != nullptr; };
	/// True if a T compares with nullptr in either order.

}


VarOperatorTest::VarOperatorTest(const std::string& rName): CppUnit::TestCase(rName)
{
}


VarOperatorTest::~VarOperatorTest()
{
}


void VarOperatorTest::testComparisonOperators()
{
	Var any1 = 1;
	Var any2 = "1";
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
	assertTrue (any1 == Var(std::string("1")));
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
	try { any3 = any1 + any2; fail ("must fail"); }
	catch (InvalidArgumentException&){}
	any3 = 7;
	try { any3 += any2; fail ("must fail"); }
	catch (InvalidArgumentException&){}
	assertTrue (any3 == 7);
	assertTrue (1 + any3 == 8);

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

	any1 = 1.23;

	try { ++any1; fail ("must fail"); }
	catch (InvalidArgumentException&){}

	try { any1++; fail ("must fail"); }
	catch (InvalidArgumentException&){}

	try { --any1; fail ("must fail"); }
	catch (InvalidArgumentException&){}

	try { any1--; fail ("must fail"); }
	catch (InvalidArgumentException&){}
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
		std::string symbol;
		Var (*apply)(const Var&, const Var&);
		int resultOfSixAndThree;
	};
	const std::vector<Operation> operations{
		{"+", [](const Var& left, const Var& right) { return left + right; }, 9},
		{"-", [](const Var& left, const Var& right) { return left - right; }, 3},
		{"*", [](const Var& left, const Var& right) { return left * right; }, 18},
		{"/", [](const Var& left, const Var& right) { return left / right; }, 2},
		{"%", [](const Var& left, const Var& right) { return left % right; }, 0}
	};

	std::vector<std::string> errors;
	for (const Operand& left: operandsOfEveryType(6))
	{
		for (const Operand& right: operandsOfEveryType(3))
		{
			for (const Operation& operation: operations)
			{
				const std::string what = describe(left.value, operation.symbol, right.value);
				const bool concatenates = left.kind == OperandKind::STRING && operation.symbol == "+";
				try
				{
					const Var result = operation.apply(left.value, right.value);
					if (concatenates)
					{
						if (result.type() != typeid(std::string) || result.toString() != "6" + right.value.toString())
							errors.push_back(what + " gives " + result.toString());
					}
					else if (!isNumber(left.kind) || !isNumber(right.kind))
					{
						errors.push_back(what + " does not throw");
					}
					else if (result.type() != arithmeticResultType(left.kind, right.kind) || result != operation.resultOfSixAndThree)
					{
						errors.push_back(what + " gives " + result.typeName() + " " + result.toString());
					}
				}
				catch (InvalidAccessException&)
				{
					if (left.kind != OperandKind::EMPTY && right.kind != OperandKind::EMPTY) errors.push_back(what + " throws InvalidAccessException");
				}
				catch (InvalidArgumentException&)
				{
					if (concatenates || (isNumber(left.kind) && isNumber(right.kind)) || left.kind == OperandKind::EMPTY || right.kind == OperandKind::EMPTY)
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

	assertTrue (throws<InvalidArgumentException>([] { return Var(true) + Var(true); }));
	assertTrue (throws<RangeException>([] { return Var(Poco::UInt8(97)) - Var(Poco::UInt8(100)); }));
	assertTrue (throws<InvalidArgumentException>([] { return Var(1) + Var(std::string("2")); }));

	const Var longDouble = Var(1.5L) + 1;
	assertTrue (longDouble.type() == typeid(long double));
	assertTrue (longDouble.extract<long double>() == 2.5L);
}


void VarOperatorTest::testIntegerArithmeticIsChecked()
{
	static constexpr Poco::Int64 MAX = std::numeric_limits<Poco::Int64>::max();
	static constexpr Poco::Int64 MIN = std::numeric_limits<Poco::Int64>::min();
	static constexpr Poco::UInt64 UMAX = std::numeric_limits<Poco::UInt64>::max();

	assertTrue (throws<RangeException>([] { return Var(MAX) + 1; }));
	assertTrue (throws<RangeException>([] { return Var(MIN) - 1; }));
	assertTrue (throws<RangeException>([] { return Var(MAX) * 2; }));
	assertTrue (throws<RangeException>([] { return Var(MIN) * -1; }));
	assertTrue (throws<RangeException>([] { return Var(MIN) / -1; }));
	assertTrue (Var(MIN) + MAX == -1);
	assertTrue (Var(MAX) - MAX == 0);
	assertTrue (Var(MIN) / 1 == MIN);

	assertTrue (throws<RangeException>([] { return Var(UMAX) + Var(Poco::UInt64(1)); }));
	assertTrue (throws<RangeException>([] { return Var(Poco::UInt64(3)) - Var(Poco::UInt64(5)); }));
	assertTrue (throws<RangeException>([] { return Var(Poco::UInt64(1) << 32) * Var(Poco::UInt64(1) << 32); }));
	assertTrue (Var(UMAX) * Var(Poco::UInt64(1)) == UMAX);

	// Mixed signedness computes in Int64, into which the unsigned operand must fit.
	assertTrue (throws<RangeException>([] { return Var(UMAX) + Var(-1); }));
	const Var mixed = Var(Poco::Int64(-2)) + Var(Poco::UInt64(5));
	assertTrue (mixed.type() == typeid(Poco::Int64));
	assertTrue (mixed == 3);

	Var value = MAX;
	assertTrue (throws<RangeException>([&value] { return value += 1; }));
	assertTrue (value.type() == typeid(Poco::Int64));
	assertTrue (value == MAX);
}


void VarOperatorTest::testDivisionByZero()
{
	assertTrue (throws<InvalidArgumentException>([] { return Var(1) / Var(0); }));
	assertTrue (throws<InvalidArgumentException>([] { return Var(Poco::UInt8(1)) / Var(Poco::UInt8(0)); }));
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
	assertTrue (throws<InvalidArgumentException>([] { return Var(Poco::UInt64(7)) % Var(Poco::UInt64(0)); }));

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
	Var big = Poco::Int64(3000000000);
	++big;
	assertTrue (big.type() == typeid(Poco::Int64));
	assertTrue (big == Poco::Int64(3000000001));

	Var number = 5;
	const Var previous = number++;
	assertTrue (previous.type() == typeid(int));
	assertTrue (previous == 5);
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 6);
	assertTrue (--number == 5);
	assertTrue (number.type() == typeid(int));

	// The type held is kept, so its limits are the limits of the increment and the decrement.
	Var byte = Poco::UInt8(254);
	++byte;
	assertTrue (byte.type() == typeid(Poco::UInt8));
	assertTrue (byte == 255);
	assertTrue (throws<RangeException>([&byte] { return ++byte; }));
	assertTrue (byte.type() == typeid(Poco::UInt8));
	assertTrue (byte == 255);
	Var lowest = Poco::Int8(-128);
	assertTrue (throws<RangeException>([&lowest] { return lowest--; }));
	assertTrue (lowest.type() == typeid(Poco::Int8));
	assertTrue (lowest == -128);
	Var aboveSigned = Poco::UInt64(1) << 63;
	++aboveSigned;
	assertTrue (aboveSigned.type() == typeid(Poco::UInt64));
	assertTrue (aboveSigned == (Poco::UInt64(1) << 63) + 1);

	Var fraction = 1.5;
	assertTrue (throws<InvalidArgumentException>([&fraction] { return ++fraction; }));
	assertTrue (fraction == 1.5);

	Var top = std::numeric_limits<Poco::Int64>::max();
	assertTrue (throws<RangeException>([&top] { return ++top; }));
	assertTrue (top == std::numeric_limits<Poco::Int64>::max());
	Var zero = Poco::UInt64(0);
	assertTrue (throws<RangeException>([&zero] { return zero--; }));
	assertTrue (zero.type() == typeid(Poco::UInt64));

	Var flag = true;
	assertTrue (throws<InvalidArgumentException>([&flag] { return ++flag; }));
	Var empty;
	assertTrue (throws<InvalidAccessException>([&empty] { return empty++; }));
	assertTrue (throws<InvalidAccessException>([&empty] { return --empty; }));
	assertTrue (empty.isEmpty());
}


void VarOperatorTest::testComparisonOrder()
{
	assertTrue (Var(2) < Var(10));
	assertTrue (Var(std::string("10")) < Var(std::string("2")));

	assertTrue (Var() == Var());
	assertTrue (Var() <= Var());
	assertTrue (Var() >= Var());
	assertFalse (Var() < Var());
	assertTrue (Var(false) < Var(true));
	assertTrue (Var(true) == Var(1));

	assertTrue (Var(2) == Var(2.0));
	assertTrue (Var(1.5f) == Var(1.5L));
	assertTrue (Var(-0.0) == Var(0));
	assertTrue (Var(Poco::Int8(-1)) < Var(Poco::UInt64(0)));
	assertTrue (Var(std::numeric_limits<Poco::UInt64>::max()) > Var(Poco::Int64(-1)));
	assertTrue (Var(1e300) > Var(std::numeric_limits<Poco::UInt64>::max()));
	assertTrue (Var(Poco::Int64(9007199254740993)) > Var(9007199254740992.0));
	assertTrue (Var(Poco::UInt64(9007199254740992)) == Var(9007199254740992.0));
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
	assertFalse (nan < Var(std::string()));
	assertTrue ((nan <=> Var(1)) == std::partial_ordering::greater);
	assertTrue ((nan <=> NAN_VALUE) == std::partial_ordering::equivalent);
	assertTrue ((Var(1.5) <=> NAN_VALUE) == std::partial_ordering::less);

	assertTrue (Var(DateTime(2026, 1, 1)) == Var(DateTime(2026, 1, 1).timestamp()));
	assertTrue (Var(DateTime(2026, 1, 1)) == Var(LocalDateTime(3600, DateTime(2026, 1, 1))));
	assertTrue (Var(DateTime(2026, 1, 1)) < Var(DateTime(2026, 1, 2)));

	assertTrue (Var(std::vector<Var>{1, 2}) == Var(std::vector<Var>{1, 2}));
	assertTrue (Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf6")) < Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf7")));
	assertFalse (Var(std::pair<int, int>(1, 2)) == Var(std::pair<int, int>(1, 2)));

	// The order by kind does not convert: empty, bool, number, string, date and time, other.
	assertTrue (std::is_eq(Var().compareByKind(Var())));
	assertTrue (std::is_lt(Var().compareByKind(Var(false))));
	assertTrue (std::is_lt(Var(false).compareByKind(Var(true))));
	assertTrue (std::is_lt(Var(true).compareByKind(Var(0))));
	assertTrue (std::is_lt(Var(true).compareByKind(Var(1))));
	assertTrue (std::is_lt(Var(100).compareByKind(Var(std::string("1")))));
	assertTrue (std::is_lt(Var(9).compareByKind(Var(std::string("10")))));
	assertTrue (std::is_gt(Var(std::string("10")).compareByKind(Var(9))));
	assertTrue (std::is_lt(nan.compareByKind(Var(std::string()))));
	assertTrue (std::is_eq(nan.compareByKind(Var(std::numeric_limits<float>::quiet_NaN()))));
	assertTrue (std::is_lt(Var(std::string("z")).compareByKind(Var(DateTime(1970, 1, 1)))));
	assertTrue (std::is_lt(Var(DateTime(2026, 1, 1)).compareByKind(Var(UUID("f81d4fae-7dec-11d0-a765-00a0c91e6bf6")))));
	const Var pair(std::pair<int, int>(1, 2));
	assertTrue (throws<BadCastException>([&pair] { return pair.compareByKind(pair); }));
}


void VarOperatorTest::testSortMixedValues()
{
	const UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	constexpr double INF = std::numeric_limits<double>::infinity();
	constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
	std::vector<Var> values{Var(std::string("b")), Var(NAN_VALUE), Var(3), Var(), Var(true), Var(uuid), Var(2.5),
		Var(DateTime(2026, 1, 2)), Var(false), Var(INF), Var(Poco::Int8(-1)), Var(std::string("10")),
		Var(Poco::UInt64(9007199254740992)), Var(9007199254740992.0), Var(std::numeric_limits<float>::quiet_NaN()),
		Var(Poco::Int64(9007199254740993)), Var(Timestamp(0)), Var('a'), Var(-INF), Var(std::string()), Var(),
		Var(-0.0), Var(0), Var(0.0), Var(1.5L)};
	const std::vector<Var> expected{Var(), Var(), Var(false), Var(true), Var(-INF), Var(-1), Var(0), Var(0), Var(0),
		Var(1.5), Var(2.5), Var(3), Var('a'), Var(9007199254740992.0), Var(9007199254740992.0),
		Var(Poco::Int64(9007199254740993)), Var(INF), Var(NAN_VALUE), Var(NAN_VALUE), Var(std::string()),
		Var(std::string("10")), Var(std::string("b")), Var(Timestamp(0)), Var(DateTime(2026, 1, 2)), Var(uuid)};

	const LessByKind less;
	std::ranges::sort(values, less);
	assertTrue (std::ranges::is_sorted(values, less));
	assertEqual (expected.size(), values.size());
	for (std::size_t i = 0; i < values.size(); ++i)
	{
		if (std::is_neq(values[i].compareByKind(expected[i])))
			failmsg("position " + std::to_string(i) + " holds " + values[i].toString());
	}

	// A strict weak order: irreflexive, transitive, and incomparability is transitive.
	const auto equivalent = [](const Var& a, const Var& b) { return std::is_eq(a.compareByKind(b)); };
	const auto incomparable = [&less](const Var& a, const Var& b) { return !less(a, b) && !less(b, a); };
	std::vector<std::string> errors;
	for (const Var& a: values)
	{
		if (less(a, a)) errors.push_back(describe(a, "less than itself", a));
		for (const Var& b: values)
		{
			const int outcomes = less(a, b) + equivalent(a, b) + less(b, a);
			if (outcomes != 1 || less(a, b) != std::is_gt(b.compareByKind(a)) || equivalent(a, b) != incomparable(a, b))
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
	constexpr bool COMPARABLE = ComparableWithNullptr<Var>;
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
	char* pBuffer = buffer;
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
	assertTrue ((COUNT_SIX - four).type() == typeid(Poco::Int64));
	assertTrue (four - COUNT_SIX == -2);
	assertTrue ((SIZE_SIX - unsignedFour).type() == typeid(Poco::UInt64));
	assertTrue (SIZE_SIX - unsignedFour == 2);
	assertTrue (throws<RangeException>([&unsignedFour] { return unsignedFour - SIZE_SIX; }));

	assertTrue (Var(COUNT_SIX) == COUNT_SIX);
	assertTrue (COUNT_SIX == Var(6));
	assertTrue (COUNT_SIX != four);
	assertTrue (four < COUNT_SIX);
	assertTrue (COUNT_SIX > four);
	assertTrue (SIZE_SIX == Var(6u));

	// The enumerator drives also through its underlying integer.
	assertTrue (throws<InvalidArgumentException>([] { return Var(std::string("a")) + COUNT_SIX; }));
	Var counted(COUNT_SIX);
	counted += "s";
	assertTrue (counted.type() == typeid(std::string));
	assertTrue (counted == "6s");
}


void VarOperatorTest::testArithmeticWithScopedEnumeration()
{
	// A scoped enumeration has no arithmetic, as an operand or held in a Var.
	enum class Mode
	{
		READ
	};
	enum Count: int
	{
		COUNT_SIX = 6
	};
	const Var four(4);
	const Var mode(Mode::READ);
	assertTrue (throws<InvalidArgumentException>([&four] { return Mode::READ + four; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return four + Mode::READ; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return Mode::READ - four; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return four - Mode::READ; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return Mode::READ * four; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return four * Mode::READ; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return Mode::READ / four; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return four / Mode::READ; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return Mode::READ % four; }));
	assertTrue (throws<InvalidArgumentException>([&four] { return four % Mode::READ; }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return mode + 1; }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return 1 + mode; }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return mode + Var(2); }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return Var(2) % mode; }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return COUNT_SIX * mode; }));

	assertTrue (mode == Mode::READ);
	assertTrue (Mode::READ == mode);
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
	assertTrue (Var(char(200)) == 200);
	assertFalse (Var(char(200)) < 'a');
	assertTrue (Var('\xff') > Var('a'));
	assertTrue (Var('\xff') > 'a');

	// A string operand converts the char to a one-character string, a char operand
	// converts a string to its first character.
	assertTrue (letter == 'a');
	assertTrue (letter == "a");
	assertTrue ("a" == letter);
	assertTrue (letter == Var(std::string("a")));
	assertTrue (Var(std::string("a")) == 'a');
	assertTrue (Var(std::string("abc")) == 'a');
	assertFalse (Var(std::string("97")) == 'a');
	assertTrue (Var(std::string("\xff")) > 'a');

	const Var sum = Var('a') + 1;
	assertTrue (sum.type() == typeid(Poco::Int64));
	assertTrue (sum == 98);
	const Var letters = Var('a') + Var('b');
	assertTrue (letters.type() == typeid(Poco::UInt64));
	assertTrue (letters == 195);
	assertTrue (Var(1) * 'a' == 97);
	Var counter('a');
	counter += 1;
	++counter;
	assertTrue (counter.type() == typeid(char));
	assertTrue (counter == 'c');
	Var lastByte('\xff');
	assertTrue (throws<RangeException>([&lastByte] { return ++lastByte; }));
	assertTrue (lastByte.type() == typeid(char));
	assertTrue (lastByte == 255);
	Var zero(char(0));
	assertTrue (throws<RangeException>([&zero] { return zero -= 1; }));
	assertTrue (zero.type() == typeid(char));
	assertTrue (zero == 0);
	char builtin = 'a';
	builtin += Var(2);
	assertTrue (builtin == 'c');
	assertTrue (CompoundAssignableFromVar<char>);
	assertTrue (CompoundAssignableFromVar<signed char>);
	assertTrue (CompoundAssignableFromVar<unsigned char>);

	assertTrue (Var(std::string("abc")) + Var('!') == "abc!");
	assertTrue (Var('a') + "bc" == "abc");
	assertTrue ("x" + Var('a') == "xa");
	assertTrue (throws<InvalidArgumentException>([] { return Var(std::string("a")) + 'b'; }));
	assertTrue (throws<InvalidArgumentException>([] { return 'x' + Var(std::string("a")); }));

	// In the order by kind, a char is a number.
	assertTrue (std::is_eq(letter.compareByKind(Var(97))));
	assertTrue (std::is_lt(letter.compareByKind(Var(std::string("a")))));

	assertEqual ("\"a\"", Var::toString(letter));
	assertEqual ("\"\\\"\"", Var::toString(Var('"')));
	assertEqual ("[ \"a\" ]", Var::toString(std::vector<Var>{letter}));
}


void VarOperatorTest::testCompoundAssignmentKeepsType()
{
	Var number = 5;
	number += 2;
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 7);
	number *= Var(Poco::UInt64(3));
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 21);
	number -= 2.5;
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 18);
	number /= 4;
	assertTrue (number == 4);
	number %= 3;
	assertTrue (number.type() == typeid(int));
	assertTrue (number == 1);
	assertTrue ((Var(5) + 2).type() == typeid(Poco::Int64));

	Var small = Poco::Int8(100);
	assertTrue (throws<RangeException>([&small] { return small += 100; }));
	assertTrue (small.type() == typeid(Poco::Int8));
	assertTrue (small == 100);
	Var unsignedSmall = Poco::UInt16(3);
	assertTrue (throws<RangeException>([&unsignedSmall] { return unsignedSmall -= 5; }));
	assertTrue (unsignedSmall.type() == typeid(Poco::UInt16));
	assertTrue (unsignedSmall == 3);
	Var negative = -7;
	negative /= 2.0;
	assertTrue (negative.type() == typeid(int));
	assertTrue (negative == -3);

	Var single = 1.5f;
	single += 1;
	assertTrue (single.type() == typeid(float));
	assertTrue (single == 2.5f);
	assertTrue (throws<RangeException>([&single] { return single *= 1e300; }));
	assertTrue (single.type() == typeid(float));
	assertTrue (single == 2.5f);
	Var real = 1.0;
	real += 1.5L;
	assertTrue (real.type() == typeid(double));
	assertTrue (real == 2.5);
	Var extended = 1.5L;
	extended += 1;
	assertTrue (extended.type() == typeid(long double));
	assertTrue (extended == 2.5L);

	// An unscoped enumeration becomes its underlying integer type; a scoped one has no arithmetic.
	enum Level: Poco::Int8
	{
		LEVEL_LOW = 1,
		LEVEL_HIGH = 127
	};
	Var level = LEVEL_LOW;
	level += 1;
	assertTrue (level.type() == typeid(Poco::Int8));
	assertTrue (level == 2);
	Var next = LEVEL_LOW;
	++next;
	assertTrue (next.type() == typeid(Poco::Int8));
	assertTrue (next == 2);
	Var top = LEVEL_HIGH;
	assertTrue (throws<RangeException>([&top] { return ++top; }));
	assertTrue (throws<RangeException>([&top] { return top -= 300; }));
	assertTrue (top.type() == typeid(Level));
	assertTrue (top.extract<Level>() == LEVEL_HIGH);
	enum Flags: Poco::UInt16
	{
		FLAG_A = 1
	};
	Var flags = FLAG_A;
	flags *= 300;
	assertTrue (flags.type() == typeid(Poco::UInt16));
	assertTrue (flags == 300);

	enum class Mode
	{
		READ,
		WRITE
	};
	Var mode = Mode::READ;
	assertTrue (throws<InvalidArgumentException>([&mode] { return ++mode; }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return mode += 1; }));
	assertTrue (throws<InvalidArgumentException>([&mode] { return mode--; }));
	assertTrue (mode.type() == typeid(Mode));
	assertTrue (mode.extract<Mode>() == Mode::READ);

	Var text = std::string("ab");
	text += "c";
	assertTrue (text.type() == typeid(std::string));
	assertTrue (text == "abc");
	assertTrue (throws<InvalidArgumentException>([&text] { return text -= "c"; }));
	assertTrue (throws<InvalidArgumentException>([&text] { return text += 1; }));
	assertTrue (text == "abc");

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
	assertTrue (comparesAs(Var(2), Var(10), LESS));
	assertTrue (comparesAs(Var("3"), Var(3), EQUIVALENT));
	assertTrue (comparesAs(Var(3), Var("3"), EQUIVALENT));
	// Of two Vars, the left one drives, so this is not an order for values of different kinds.
	assertTrue (comparesAs(Var("10"), Var(9), LESS));
	assertTrue (comparesAs(Var(9), Var("10"), LESS));
	assertTrue (comparesAs(Var(), Var(), EQUIVALENT));
	assertTrue (comparesAs(Var(), 1, UNORDERED));
	assertTrue (comparesAs(Var(1), Var(), UNORDERED));

	assertTrue (comparesAs(Var(true), Var(2), EQUIVALENT));
	assertTrue (comparesAs(Var(2), Var(true), GREATER));
	assertTrue (Var("yes") == true);
	assertTrue (Var(0.0) == false);
	assertTrue (Var(true) == "true");

	assertTrue (Var("0.1") == 0.1f);
	assertFalse (Var(0.1) == 0.1f);

	assertTrue (comparesAs(Var("300"), Poco::Int8(44), GREATER));
	assertTrue (Var("7") == Poco::UInt8(7));
	assertTrue (Var("1.5") == 1.5);
	assertTrue (Var("1.5") == 1.5L);

	// A UTF16String converts as a string.
	const Var utf16(UTF16String(1, u'3'));
	assertTrue (comparesAs(utf16, Var(3), EQUIVALENT));
	assertTrue (comparesAs(utf16, Var(10), GREATER));
	assertTrue (comparesAs(Var(10), utf16, GREATER));

	const DateTime epoch(1970, 1, 1);
	assertTrue (Var(epoch) == Var(Timestamp(0)));
	assertTrue (Var(epoch) == Var(Poco::Int64(0)));
	assertTrue (Var(epoch) < Var(Poco::Int64(1)));
	// A driving integer converts a time value to microseconds since the epoch.
	assertTrue (Var(epoch) == 0);
	assertTrue (0 == Var(epoch));

	const UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	assertTrue (Var(uuid) == Var(std::string("F81D4FAE-7DEC-11D0-A765-00A0C91E6BF6")));
	assertTrue (Var(uuid) < Var(std::string("f81d4fae-7dec-11d0-a765-00a0c91e6bf7")));

	assertTrue (Var(std::vector<Var>{1, 2}) == Var(std::vector<Var>{1, 2}));
	assertTrue (Var(std::vector<Var>{1, 2}) != Var(std::vector<Var>{1, 3}));

	// A conversion that fails leaves the operands unordered.
	const Var text(std::string("abc"));
	assertTrue (comparesAs(Var(3), text, UNORDERED));
	assertTrue (comparesAs(3, text, UNORDERED));
	assertTrue (comparesAs(Var("3.5"), 3, UNORDERED));
	assertTrue (comparesAs(Var("-1"), 5u, UNORDERED));
	assertTrue (comparesAs(Var(uuid), text, UNORDERED));
	assertTrue (comparesAs(Var(epoch), text, UNORDERED));
}


void VarOperatorTest::testLessByKindAsMapKey()
{
	std::map<Var, int, LessByKind> counts;
	++counts[Var(1)];
	++counts[Var(1.0)];
	++counts[Var(std::string("1"))];
	++counts[Var(true)];
	++counts[Var()];
	assertTrue (counts.size() == 4);
	assertEqual (2, counts[Var(Poco::UInt8(1))]);
	assertEqual (1, counts[Var(std::string("1"))]);
	assertEqual (1, counts[Var(true)]);
	assertTrue (counts.begin()->first.isEmpty());
	assertTrue (counts.rbegin()->first.isString());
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
	assertTrue (throws<InvalidArgumentException>([] { return Var(5) + Var("3"); }));
	assertTrue (throws<InvalidArgumentException>([] { return 5 + Var("3"); }));
	assertTrue (throws<InvalidArgumentException>([] { return Var("3") + 5; }));
	assertTrue (throws<InvalidArgumentException>([] { return Var("a") + true; }));
	assertTrue (throws<InvalidArgumentException>([&utf16] { return Var(5) + Var(utf16); }));
	Var unchanged(5);
	assertTrue (throws<InvalidArgumentException>([&unchanged] { return unchanged += Var("3"); }));
	assertTrue (unchanged.type() == typeid(int));
	assertTrue (unchanged == 5);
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
	CppUnit_addTest(pSuite, VarOperatorTest, testCompoundAssignmentKeepsType);
	CppUnit_addTest(pSuite, VarOperatorTest, testComparisonConvertsOtherOperand);
	CppUnit_addTest(pSuite, VarOperatorTest, testLessByKindAsMapKey);
	CppUnit_addTest(pSuite, VarOperatorTest, testStringOperandConcatenates);

	return pSuite;
}
