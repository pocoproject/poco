//
// VarConversionTest.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarConversionTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "VarConversionTest.h"
#include "VarTestSupport.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/UUID.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Timezone.h"
#include "Poco/Types.h"
#include "Poco/NumberFormatter.h"
#include "Poco/UTFString.h"
#include "Poco/UnicodeConverter.h"
#include <array>
#include <list>
#include <deque>
#include <ranges>
#include <type_traits>
#include <bit>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <string>
#include <typeinfo>
#include <vector>


using namespace Poco;
using namespace Poco::Dynamic;
using namespace VarTestSupport;


namespace {


struct ExactInteger
	/// An integer as sign and magnitude, which holds the limits of all integer types.
{
	bool negative = false;
	Poco::UInt64 magnitude = 0;
};


template <typename T>
[[nodiscard]] bool holdsExactly(const ExactInteger& value)
	/// Returns true if T represents value exactly; char as an unsigned byte.
{
	if constexpr (std::is_same_v<T, char>)
		return holdsExactly<unsigned char>(value);
	else if constexpr (std::is_floating_point_v<T>)
		return value.magnitude == 0 ||
			static_cast<int>(std::bit_width(value.magnitude >> std::countr_zero(value.magnitude))) <= std::numeric_limits<T>::digits;
	else if (value.negative)
		return std::is_signed_v<T> && value.magnitude - 1 <= static_cast<Poco::UInt64>(std::numeric_limits<T>::max());
	else
		return value.magnitude <= static_cast<Poco::UInt64>(std::numeric_limits<T>::max());
}


template <typename T>
[[nodiscard]] T valueOf(const ExactInteger& value)
	/// Returns value as a T, which must hold it exactly.
{
	if constexpr (std::is_same_v<T, char>)
		return static_cast<char>(static_cast<unsigned char>(value.magnitude));
	else if constexpr (std::is_floating_point_v<T>)
		return value.negative ? -static_cast<T>(value.magnitude) : static_cast<T>(value.magnitude);
	else if (value.negative)
		return static_cast<T>(-static_cast<T>(value.magnitude - 1) - 1);
	else
		return static_cast<T>(value.magnitude);
}


template <typename T>
void addLimitsOf(std::vector<ExactInteger>& values)
	/// Adds the lowest and the highest value of the integer type T and their neighbours.
{
	const Poco::UInt64 max = static_cast<Poco::UInt64>(std::numeric_limits<T>::max());
	values.push_back({false, max});
	values.push_back({false, max - 1});
	if (max < std::numeric_limits<Poco::UInt64>::max()) values.push_back({false, max + 1});
	if constexpr (std::is_signed_v<T>)
	{
		values.push_back({true, max + 1});
		values.push_back({true, max});
		values.push_back({true, max + 2});
	}
}


[[nodiscard]] std::vector<ExactInteger> integerBoundaries()
	/// The integers at which a conversion between arithmetic types can change from a value to a RangeException.
{
	std::vector<ExactInteger> values{{false, 0}, {false, 1}, {true, 1}, {false, 2}, {true, 2},
		{false, (Poco::UInt64{1} << 24) + 1}, {false, (Poco::UInt64{1} << 53) + 1}, {true, (Poco::UInt64{1} << 53) + 1}};
	addLimitsOf<signed char>(values);
	addLimitsOf<unsigned char>(values);
	addLimitsOf<short>(values);
	addLimitsOf<unsigned short>(values);
	addLimitsOf<int>(values);
	addLimitsOf<unsigned>(values);
	addLimitsOf<long>(values);
	addLimitsOf<unsigned long>(values);
	addLimitsOf<long long>(values);
	addLimitsOf<unsigned long long>(values);
	return values;
}


template <typename F, typename S>
void addFloatingLimitsOf(std::vector<S>& values)
	/// Adds the highest and lowest finite value of the floating-point type F,
	/// and the next values of S beyond them, if S holds them.
{
	if constexpr (std::numeric_limits<F>::max_exponent <= std::numeric_limits<S>::max_exponent)
	{
		const S max = std::numeric_limits<F>::max();
		values.push_back(max);
		values.push_back(-max);
		if (max < std::numeric_limits<S>::max())
		{
			values.push_back(std::nextafter(max, std::numeric_limits<S>::infinity()));
			values.push_back(-std::nextafter(max, std::numeric_limits<S>::infinity()));
		}
	}
}


template <typename S>
[[nodiscard]] auto boundariesOf()
	/// The values of S at which a conversion to another arithmetic type can
	/// change from a value to a RangeException.
{
	if constexpr (std::is_same_v<S, bool>)
	{
		// Not std::vector<bool>, in which GCC 12 and 13 report a false null dereference.
		return std::array<bool, 2>{false, true};
	}
	else
	{
		std::vector<S> values;
		for (const auto& value: integerBoundaries())
		{
			if (holdsExactly<S>(value)) values.push_back(valueOf<S>(value));
		}
		if constexpr (std::is_floating_point_v<S>)
		{
			values.insert(values.end(), {S{0.5}, S{-0.5}, S{255.5}, S{-128.5},
				std::numeric_limits<S>::denorm_min(), std::numeric_limits<S>::infinity(),
				-std::numeric_limits<S>::infinity(), std::numeric_limits<S>::quiet_NaN()});
			addFloatingLimitsOf<float>(values);
			addFloatingLimitsOf<double>(values);
			addFloatingLimitsOf<long double>(values);
		}
		return values;
	}
}


template <typename T, typename S>
[[nodiscard]] bool converts(S value)
	/// Returns true if the conversion rule of Var gives a T for value, false if it gives a RangeException.
{
	using Target = std::conditional_t<std::is_same_v<T, char>, unsigned char, T>;
	if constexpr (std::is_same_v<T, bool> || std::is_same_v<S, bool>)
	{
		return true;
	}
	else if constexpr (std::is_same_v<S, char>)
	{
		return converts<T>(static_cast<unsigned char>(value));
	}
	else if constexpr (std::is_integral_v<S>)
	{
		const bool negative = std::cmp_less(value, 0);
		const Poco::UInt64 magnitude = negative ? Poco::UInt64{0} - static_cast<Poco::UInt64>(value) : static_cast<Poco::UInt64>(value);
		return holdsExactly<Target>(ExactInteger{.negative = negative, .magnitude = magnitude});
	}
	else if constexpr (std::is_floating_point_v<Target>)
	{
		return !std::isfinite(value) || std::fabs(static_cast<long double>(value)) <= static_cast<long double>(std::numeric_limits<Target>::max());
	}
	else
	{
		const long double limit = std::ldexp(1.0L, std::numeric_limits<Target>::digits);
		const long double lowest = std::is_signed_v<Target> ? -limit : 0.0L;
		const long double truncated = std::trunc(static_cast<long double>(value));
		return truncated >= lowest && truncated < limit;
	}
}


template <typename T, typename S>
[[nodiscard]] T convertedValue(S value)
	/// Returns value converted to T as Var converts it, for a value that converts.
{
	if constexpr (std::is_same_v<S, char>)
		return convertedValue<T>(static_cast<unsigned char>(value));
	else if constexpr (std::is_same_v<T, char>)
		return static_cast<char>(static_cast<unsigned char>(value));
	else
		return static_cast<T>(value);
}


template <typename T, typename Values>
void checkConversionsTo(const Values& values, std::vector<std::string>& errors)
	/// Converts each value to T and adds a description of each result
	/// that differs from converts() and convertedValue() to errors.
{
	using S = std::ranges::range_value_t<Values>;
	for (const S value: values)
	{
		const std::string what = Poco::demangle<S>() + " " + std::to_string(value) + " to " + Poco::demangle<T>();
		try
		{
			const T result = Var(value).convert<T>();
			const T expected = convertedValue<T>(value);
			bool same = (result == expected);
			if constexpr (std::is_floating_point_v<T>)
				same = same || (std::isnan(result) && std::isnan(expected));
			if (!converts<T>(value)) errors.push_back(what + ": no RangeException");
			else if (!same) errors.push_back(what + ": wrong value");
		}
		catch (const Poco::RangeException&)
		{
			if (converts<T>(value)) errors.push_back(what + ": RangeException");
		}
		catch (const Poco::Exception& exc)
		{
			errors.push_back(what + ": " + exc.displayText());
		}
	}
}


template <typename S>
void checkConversionsFrom(std::vector<std::string>& errors)
	/// Converts the boundary values of S to every type that Var converts numbers to.
{
	const auto values = boundariesOf<S>();
	checkConversionsTo<Poco::Int8>(values, errors);
	checkConversionsTo<Poco::Int16>(values, errors);
	checkConversionsTo<Poco::Int32>(values, errors);
	checkConversionsTo<Poco::Int64>(values, errors);
	checkConversionsTo<Poco::UInt8>(values, errors);
	checkConversionsTo<Poco::UInt16>(values, errors);
	checkConversionsTo<Poco::UInt32>(values, errors);
	checkConversionsTo<Poco::UInt64>(values, errors);
	checkConversionsTo<long>(values, errors);
	checkConversionsTo<unsigned long>(values, errors);
	checkConversionsTo<long long>(values, errors);
	checkConversionsTo<unsigned long long>(values, errors);
	checkConversionsTo<float>(values, errors);
	checkConversionsTo<double>(values, errors);
	checkConversionsTo<char>(values, errors);
	checkConversionsTo<bool>(values, errors);
}


enum class Letter: char
{
	A = 'A',
	HIGH = '\xe9'
};

}


VarConversionTest::VarConversionTest(const std::string& rName): CppUnit::TestCase(rName)
{
}


VarConversionTest::~VarConversionTest() = default;


void VarConversionTest::testInt8()
{
	constexpr Poco::Int8 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::Int8));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const Int8 value = a1.extract<Int8>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testInt16()
{
	constexpr Poco::Int16 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::Int16));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const Int16 value = a1.extract<Int16>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int32>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testInt32()
{
	constexpr Poco::Int32 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::Int32));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const Int32 value = a1.extract<Int32>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testInt64()
{
	constexpr Poco::Int64 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::Int64));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const Int64 value = a1.extract<Int64>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);

	{
		// Convert a negative integer to a double
		const Poco::Int64 srcNegative = -32;
		const Var aNegative = srcNegative;
		const double valueFloat = aNegative.convert<double>();
		assertTrue (valueFloat == -32.0F);
	}
}


void VarConversionTest::testUInt8()
{
	constexpr Poco::UInt8 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::UInt8));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const UInt8 value = a1.extract<UInt8>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testUInt16()
{
	constexpr Poco::UInt16 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::UInt16));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const UInt16 value = a1.extract<UInt16>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testUInt32()
{
	constexpr Poco::UInt32 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::UInt32));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const UInt32 value = a1.extract<UInt32>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testUInt64()
{
	constexpr Poco::UInt64 src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(Poco::UInt64));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const UInt64 value = a1.extract<UInt64>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testBool()
{
	constexpr bool src = true;
	Var a1 = src;

	assertTrue (a1.type() == typeid(bool));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 1);
	assertTrue (s15 == 1);
	assertTrue (s16 == 1);
	assertTrue (s17 == 1);
	assertTrue (s1 == "true");
	assertTrue (s2 == 1);
	assertTrue (s3 == 1);
	assertTrue (s4 == 1);
	assertTrue (s5 == 1);
	assertTrue (s6 == 1);
	assertTrue (s7 == 1);
	assertTrue (s8 == 1);
	assertTrue (s9 == 1);
	assertTrue (s10 == 1.0f);
	assertTrue (s11 == 1.0);
	assertTrue (s12);
	assertTrue (s13 == '\x1');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const bool value = a1.extract<bool>();
	assertTrue (value);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}
}


void VarConversionTest::testChar()
{
	constexpr char src = ' ';
	Var a1 = src;

	assertTrue (a1.type() == typeid(char));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == " ");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const char value = a1.extract<char>();
	assertTrue (value == ' ');

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}
}


void VarConversionTest::testFloat()
{
	const Var any("0");
	static_cast<void>(static_cast<float>(any));

	constexpr float src = 32.0F;
	Var a1 = src;

	assertTrue (a1.type() == typeid(float));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const float value = a1.extract<float>();
	assertTrue (value == 32.0F);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1.0f;
	assertTrue (a3 == 33.0f);
	a3 = a1 - 1.0f;
	assertTrue (a3 == 31.0f);
	a3 += 1.0f;
	assertTrue (a3 == 32.0F);
	a3 -= 1.0f;
	assertTrue (a3 == 31.0f);
	a3 = a1 / 2.0f;
	assertTrue (a3 == 16.0f);
	a3 = a1 * 2.0f;
	assertTrue (a3 == 64.0f);
	a3 /= 2.0f;
	assertTrue (a3 == 32.0F);
	a3 *= 2.0f;
	assertTrue (a3 == 64.0f);
}


void VarConversionTest::testDouble()
{
	constexpr double d = 0;
	const Var v(d);
	static_cast<void>(static_cast<float>(v));

	constexpr double src = 32.0;
	Var a1 = src;

	assertTrue (a1.type() == typeid(double));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const double value = a1.extract<double>();
	assertTrue (value == 32.0);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}


	Var a3 = a1 + 1.0;
	assertTrue (a3 == 33.0);
	a3 = a1 - 1.0;
	assertTrue (a3 == 31.0);
	a3 += 1.0;
	assertTrue (a3 == 32.0);
	a3 -= 1.0;
	assertTrue (a3 == 31.0);
	a3 = a1 / 2.0;
	assertTrue (a3 == 16.0);
	a3 = a1 * 2.0;
	assertTrue (a3 == 64.0);
	a3 /= 2.0;
	assertTrue (a3 == 32.0);
	a3 *= 2.0;
	assertTrue (a3 == 64.0);
}


void VarConversionTest::testString()
{
	Var a1("32");

	assertTrue (a1.type() == typeid(std::string));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12 = false;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == '3');

	const std::string& value = a1.extract<std::string>();
	assertTrue (value == "32");

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a4(123);
	const std::string s("456");
	const Var a5 = a4 + s;
	assertTrue (a5 == "123456");
	a4 += s;
	assertTrue (a4 == "123456");
	const Var a6 = a4 + "789";
	assertTrue (a6 == "123456789");
	a4 += "789";
	assertTrue (a4 == "123456789");

	a4 = "";
	assertTrue (!a4);
	a4 = "0";
	assertTrue (!a4);
	a4 = "FaLsE";
	assertTrue (!a4);
}


void VarConversionTest::testLong()
{
	constexpr long src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(long));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const long value = a1.extract<long>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testULong()
{
	constexpr unsigned long src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(unsigned long));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const unsigned long value = a1.extract<unsigned long>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}

void VarConversionTest::testLongLong()
{
	constexpr long long src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(long long));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const long long value = a1.extract<long long>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testULongLong()
{
	constexpr unsigned long long src = 32;
	Var a1 = src;

	assertTrue (a1.type() == typeid(unsigned long long));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const unsigned long long value = a1.extract<unsigned long long>();
	assertTrue (value == 32);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	Var a3 = a1 + 1;
	assertTrue (a3 == 33);
	a3 = a1 - 1;
	assertTrue (a3 == 31);
	a3 += 1;
	assertTrue (a3 == 32);
	a3 -= 1;
	assertTrue (a3 == 31);
	a3 = a1 / 2;
	assertTrue (a3 == 16);
	a3 = a1 * 2;
	assertTrue (a3 == 64);
	a3 /= 2;
	assertTrue (a3 == 32);
	a3 *= 2;
	assertTrue (a3 == 64);
}


void VarConversionTest::testEnumType()
{
	enum class src {
		value = 32
	};

	Var a1 = src::value;

	assertTrue (a1.type() == typeid(src));

	std::string s1;
	Poco::Int8 s2;
	Poco::Int16 s3;
	Poco::Int32 s4;
	Poco::Int64 s5;
	Poco::UInt8 s6;
	Poco::UInt16 s7;
	Poco::UInt32 s8;
	Poco::UInt64 s9;
	float s10;
	double s11;
	bool s12;
	char s13;
	a1.convert(s1);
	a1.convert(s2);
	a1.convert(s3);
	a1.convert(s4);
	a1.convert(s5);
	a1.convert(s6);
	a1.convert(s7);
	a1.convert(s8);
	a1.convert(s9);
	a1.convert(s10);
	a1.convert(s11);
	a1.convert(s12);
	a1.convert(s13);
	long s14;
	unsigned long s15;
	long long s16;
	unsigned long long s17;
	a1.convert(s14);
	a1.convert(s15);
	a1.convert(s16);
	a1.convert(s17);
	assertTrue (s14 == 32);
	assertTrue (s15 == 32);
	assertTrue (s16 == 32);
	assertTrue (s17 == 32);
	assertTrue (s1 == "32");
	assertTrue (s2 == 32);
	assertTrue (s3 == 32);
	assertTrue (s4 == 32);
	assertTrue (s5 == 32);
	assertTrue (s6 == 32);
	assertTrue (s7 == 32);
	assertTrue (s8 == 32);
	assertTrue (s9 == 32);
	assertTrue (s10 == 32.0F);
	assertTrue (s11 == 32.0);
	assertTrue (s12);
	assertTrue (s13 == ' ');
	const Var a2(a1);
	std::string t2;
	a2.convert(t2);
	assertTrue (s1 == t2);

	const src value = a1.extract<src>();
	assertTrue (value == src::value);

	try
	{
		static_cast<void>(a1.extract<Int16>());
		fail("bad cast - must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	// A Var holding a scoped enumeration computes with its underlying integer.
	assertTrue ((a1 + 1).type() == typeid(int));
	assertTrue (a1 + 1 == 33);
	assertTrue (a1 - 1 == 31);
	assertTrue (a1 / 2 == 16);
	assertTrue (a1 * 2 == 64);

	enum class charSrc: char {
		value = 'A'
	};

	const Var c1 = charSrc::value;
	assertTrue (c1.convert<Int8>() == 65);
	assertTrue (c1.convert<UInt8>() == 65);
	assertTrue (c1.convert<Int64>() == 65);
	assertTrue (c1.convert<UInt64>() == 65);
}


void VarConversionTest::testConversionOperator()
{
	Var any("42");
	const int i = any;
	assertTrue (i == 42);
	assertTrue (any == i);

	any = 123;
	std::string s1 = any.convert<std::string>();
	assertTrue (s1 == "123");
	assertTrue (s1 == any);
	assertTrue (any == s1);
	assertTrue ("123" == any);

	any = 321;
	s1 = any.convert<std::string>();
	assertTrue (s1 == "321");

	any = "456";
	assertTrue (any == "456");
	assertTrue ("456" == any);

	any = 789;
	const std::string s2 = any.convert<std::string>();
	assertTrue (s2 == "789");
	assertTrue (s2 == any);
	assertTrue (any == s2);
	assertTrue ("789" == any);

	const Var any2 = "1.5";
	const double d = any2;
	assertTrue (d == 1.5);
	assertTrue (any2 == d);
}


void VarConversionTest::testLimitsInt()
{
	testLimitsSigned<Int16, Int8>();
	testLimitsSigned<Int32, Int8>();
	testLimitsSigned<Int64, Int8>();
	testLimitsFloatToInt<float, Int8>();
	testLimitsFloatToInt<double, Int8>();

	testLimitsSigned<Int32, Int16>();
	testLimitsSigned<Int64, Int16>();
	testLimitsFloatToInt<float, Int16>();
	testLimitsFloatToInt<double, Int16>();

	testLimitsSigned<Int64, Int32>();
	testLimitsFloatToInt<float, Int32>();
	testLimitsFloatToInt<double, Int32>();

	testLimitsFloatToInt<float, Int64>();
	testLimitsFloatToInt<double, Int64>();

	testLimitsSignedUnsigned<Int8, UInt8>();
	testLimitsSignedUnsigned<Int16, UInt8>();
	testLimitsSignedUnsigned<Int32, UInt8>();
	testLimitsSignedUnsigned<Int64, UInt8>();
	testLimitsFloatToInt<float, UInt8>();
	testLimitsFloatToInt<double, UInt8>();

	testLimitsSignedUnsigned<Int8, UInt16>();
	testLimitsSignedUnsigned<Int16, UInt16>();
	testLimitsSignedUnsigned<Int32, UInt16>();
	testLimitsSignedUnsigned<Int64, UInt16>();
	testLimitsFloatToInt<float, UInt16>();
	testLimitsFloatToInt<double, UInt16>();

	testLimitsSignedUnsigned<Int8, UInt32>();
	testLimitsSignedUnsigned<Int16, UInt32>();
	testLimitsSignedUnsigned<Int32, UInt32>();
	testLimitsSignedUnsigned<Int64, UInt32>();
	testLimitsFloatToInt<float, UInt32>();
	testLimitsFloatToInt<double, UInt32>();

	testLimitsSignedUnsigned<Int8, UInt64>();
	testLimitsSignedUnsigned<Int16, UInt64>();
	testLimitsSignedUnsigned<Int32, UInt64>();
	testLimitsSignedUnsigned<Int64, UInt64>();
	testLimitsFloatToInt<float, UInt64>();
	testLimitsFloatToInt<double, UInt64>();

	testLimitsUnsigned<UInt16, UInt8>();
	testLimitsUnsigned<UInt32, UInt8>();
	testLimitsUnsigned<UInt64, UInt8>();

	testLimitsUnsigned<UInt32, UInt16>();
	testLimitsUnsigned<UInt64, UInt16>();

	testLimitsUnsigned<UInt64, UInt32>();
}


void VarConversionTest::testLimitsFloat()
{
	if (std::numeric_limits<double>::max() != std::numeric_limits<float>::max())
	{
		constexpr double iMin = -1 * std::numeric_limits<float>::max();
		Var da = iMin * 10;
		try { [[maybe_unused]] float f; f = da; fail("must throw", __LINE__, __FILE__); }
		catch (RangeException&) {}

		constexpr double iMax = std::numeric_limits<float>::max();
		da = iMax * 10;
		try { [[maybe_unused]] float f; f = da; fail("must throw", __LINE__, __FILE__); }
		catch (RangeException&) {}
	}

	int64_t i = std::numeric_limits<int>::max();
	Var anyInt = i;
	try { static_cast<void>(anyInt.convert<float>()); fail("must throw", __LINE__, __FILE__); }
	catch (RangeException&) {}

	Var anyFloat = 1.0f;
	anyFloat = i;
	static_cast<void>(anyFloat.convert<int>());
	assertTrue (anyFloat.convert<int64_t>() == i);

	try { static_cast<void>(static_cast<float>(anyFloat)); fail("must throw", __LINE__, __FILE__); }
	catch (Poco::RangeException&) {}

	i = std::numeric_limits<int64_t>::max();
	anyInt = i;

	float f = 0.f;
	try { f = anyInt.convert<float>(); fail("must throw", __LINE__, __FILE__); }
	catch (Poco::RangeException&) {}
	i = static_cast<int64_t>(f);
	assertTrue (0 == i);

	double d = 0.;
	try { d = anyInt.convert<double>(); fail("must throw", __LINE__, __FILE__); }
	catch (Poco::RangeException&) {}
	i = static_cast<int64_t>(d);
	assertTrue (0 == i);
}


void VarConversionTest::testLongConvertsAtItsWidth()
{
	if constexpr (sizeof(long) == sizeof(Poco::Int64))
	{
		const long big = std::numeric_limits<long>::max();
		try { static_cast<void>(Var(big).convert<Poco::Int32>()); fail("must throw"); }
		catch (RangeException&) {}
		long converted = 0;
		Var(big).convert(converted);
		assertTrue (converted == big);
		assertTrue (Var(std::numeric_limits<Poco::Int64>::max()).convert<long>() == big);
		unsigned long convertedUnsigned = 0;
		Var(std::numeric_limits<Poco::UInt64>::max()).convert(convertedUnsigned);
		assertTrue (convertedUnsigned == std::numeric_limits<unsigned long>::max());
		assertTrue (Var(big).convert<Timestamp>() == Timestamp(std::numeric_limits<Poco::Int64>::max()));
	}
	else
	{
		try { static_cast<void>(Var(static_cast<Poco::Int64>(5000000000LL)).convert<long>()); fail("must throw"); }
		catch (RangeException&) {}
		assertTrue (Var(static_cast<Poco::Int64>(-7)).convert<long>() == -7);
	}
	assertTrue (Var(1700000000000000LL).convert<Timestamp>() == Timestamp(1700000000000000LL));
	assertTrue (Var(1700000000000000ULL).convert<DateTime>() == DateTime(Timestamp(1700000000000000LL)));
}


void VarConversionTest::testIntegerToFloatingPointIsExact()
{
	try { static_cast<void>(Var(static_cast<Poco::Int32>(16777217)).convert<float>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(Var(static_cast<Poco::Int64>(9007199254740993LL)).convert<double>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(Var(std::numeric_limits<Poco::Int64>::max()).convert<double>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(Var(std::numeric_limits<Poco::UInt64>::max()).convert<float>()); fail("must throw"); }
	catch (RangeException&) {}

	assertTrue (Var(static_cast<Poco::Int32>(1 << 30)).convert<float>() == 1073741824.0f);
	assertTrue (Var(static_cast<Poco::Int64>(1000000000000000000LL)).convert<double>() == 1e18);
	assertTrue (Var(std::numeric_limits<Poco::Int64>::min()).convert<double>() == -9223372036854775808.0);
	assertTrue (Var(static_cast<Poco::UInt32>(16777216)).convert<float>() == 16777216.0f);
}


void VarConversionTest::testStringToTimeUsesZoneOffset()
{
	const Var str(std::string("2024-01-01T10:00:00+02:00"));
	assertTrue (str.convert<Timestamp>() == DateTime(2024, 1, 1, 8).timestamp());
	assertTrue (str.convert<DateTime>() == DateTime(2024, 1, 1, 8));
	const LocalDateTime local = str.convert<LocalDateTime>();
	assertEqual (7200, local.tzd());
	assertEqual (10, local.hour());
	assertTrue (local.utc() == DateTime(2024, 1, 1, 8));

	const Var utf16(UnicodeConverter::to<UTF16String>(std::string("2024-01-01T10:00:00-01:30")));
	assertTrue (utf16.convert<DateTime>() == DateTime(2024, 1, 1, 11, 30));
	assertTrue (utf16.convert<Timestamp>() == DateTime(2024, 1, 1, 11, 30).timestamp());
}


void VarConversionTest::testEmptyUTF16StringIsFalse()
{
	assertTrue (!Var(UTF16String()).convert<bool>());
	assertTrue (!Var(UnicodeConverter::to<UTF16String>(std::string("false"))).convert<bool>());
	assertTrue (Var(UnicodeConverter::to<UTF16String>(std::string("x"))).convert<bool>());
}


void VarConversionTest::testEpochMicrosecondsOutsideDateTimeRange()
{
	const DateTime firstDateTime(0, 1, 1);
	const DateTime lastDateTime(9999, 12, 31, 23, 59, 59, 999, 999);
	const Poco::Int64 first = firstDateTime.timestamp().epochMicroseconds();
	const Poco::Int64 last = lastDateTime.timestamp().epochMicroseconds();
	assertTrue (Var(first).convert<DateTime>() == firstDateTime);
	assertTrue (Var(last).convert<DateTime>() == lastDateTime);
	// Windows cannot determine the local time zone of a time before 1970.
	const DateTime laterDateTime(2000, 1, 1);
	assertTrue (Var(laterDateTime.timestamp().epochMicroseconds()).convert<LocalDateTime>().utc() == laterDateTime);

	for (const Poco::Int64 outside: {first - 1, last + 1, static_cast<Poco::Int64>(400000000000000000LL),
		std::numeric_limits<Poco::Int64>::max(), std::numeric_limits<Poco::Int64>::min()})
	{
		try { static_cast<void>(Var(outside).convert<DateTime>()); fail("must throw"); }
		catch (RangeException&) {}
		try { static_cast<void>(Var(outside).convert<LocalDateTime>()); fail("must throw"); }
		catch (RangeException&) {}
	}

	assertTrue (Var(std::numeric_limits<Poco::Int64>::max()).convert<Timestamp>() == Timestamp(std::numeric_limits<Poco::Int64>::max()));
	try { static_cast<void>(Var(std::numeric_limits<Poco::UInt64>::max()).convert<Timestamp>()); fail("must throw"); }
	catch (RangeException&) {}
}


void VarConversionTest::testEveryIntegerTypeConvertsToTimeValues()
{
	assertTrue (Var(static_cast<Poco::Int8>(-5)).convert<Timestamp>() == Timestamp(-5));
	assertTrue (Var(static_cast<Poco::UInt8>(200)).convert<Timestamp>() == Timestamp(200));
	assertTrue (Var(static_cast<Poco::Int16>(-1000)).convert<Timestamp>() == Timestamp(-1000));
	assertTrue (Var(static_cast<Poco::UInt16>(60000)).convert<DateTime>() == DateTime(Timestamp(60000)));
	assertTrue (Var(static_cast<Poco::Int32>(-2000000000)).convert<DateTime>() == DateTime(Timestamp(-2000000000)));
	assertTrue (Var(static_cast<Poco::UInt32>(4000000000U)).convert<Timestamp>() == Timestamp(4000000000LL));
	assertTrue (Var(static_cast<Poco::UInt32>(4000000000U)).convert<LocalDateTime>().utc() ==
		DateTime(Timestamp(4000000000LL)));
	assertTrue (Var(static_cast<short>(7)).convert<Timestamp>() == Timestamp(7));
	assertTrue (Var(7U).convert<Timestamp>() == Timestamp(7));
	assertTrue (Var(7L).convert<DateTime>() == DateTime(Timestamp(7)));
	assertTrue (Var(7UL).convert<Timestamp>() == Timestamp(7));

	assertTrue (throws<BadCastException>([] { return Var('a').convert<Timestamp>(); }));
	assertTrue (throws<BadCastException>([] { return Var(true).convert<Timestamp>(); }));
	assertTrue (throws<BadCastException>([] { return Var(true).convert<DateTime>(); }));
	assertTrue (throws<BadCastException>([] { return Var(1.5).convert<Timestamp>(); }));
}


void VarConversionTest::testNegativeEpochToUnsigned()
{
	try { static_cast<void>(Var(Timestamp(-1)).convert<Poco::UInt64>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(Var(DateTime(1969, 12, 31)).convert<Poco::UInt64>()); fail("must throw"); }
	catch (RangeException&) {}
	try
	{
		static_cast<void>(Var(LocalDateTime(0, DateTime(1969, 12, 31))).convert<unsigned long long>());
		fail("must throw");
	}
	catch (RangeException&) {}

	assertTrue (Var(Timestamp(-1)).convert<Poco::Int64>() == -1);
	assertTrue (Var(Timestamp(5)).convert<Poco::UInt64>() == 5);
}


void VarConversionTest::testIsArrayOnlyForContainers()
{
	assertTrue (!Var(1.0L).isArray());
	assertTrue (!Var(Number::SMALL).isArray());
	assertTrue (!Var(Dummy(1)).isArray());
	assertTrue (!Var(Poco::UUID()).isArray());
	assertTrue (Var(std::vector<Var>()).isArray());
	assertTrue (Var(std::list<Var>()).isArray());
	assertTrue (Var(std::deque<Var>()).isArray());
}


void VarConversionTest::testCharConvertsAsUnsignedByte()
{
	const Var high('\xff');
	assertTrue (high.convert<Poco::Int16>() == 255);
	assertTrue (high.convert<Poco::Int64>() == 255);
	assertTrue (high.convert<long long>() == 255);
	assertTrue (high.convert<unsigned long long>() == 255);
	assertTrue (high.convert<float>() == 255.0f);
	assertTrue (high.convert<double>() == 255.0);
	try { static_cast<void>(high.convert<Poco::Int8>()); fail("must throw"); }
	catch (RangeException&) {}

	assertTrue (Var(255).convert<char>() == '\xff');
	assertTrue (Var(static_cast<Poco::UInt8>(200)).convert<char>() == '\xc8');
	assertTrue (Var(255.5).convert<char>() == '\xff');
	try { static_cast<void>(Var(static_cast<Poco::Int8>(-1)).convert<char>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(Var(static_cast<Poco::Int16>(-1)).convert<char>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(Var(256).convert<char>()); fail("must throw"); }
	catch (RangeException&) {}
	assertTrue (Var(-0.5).convert<char>() == '\0');
	try { static_cast<void>(Var(-1.0).convert<char>()); fail("must throw"); }
	catch (RangeException&) {}
}


void VarConversionTest::testNumbersConvertToUTF16String()
{
	const UTF16String expected = UnicodeConverter::to<UTF16String>(std::string("42"));
	assertTrue (Var(42).convert<UTF16String>() == expected);
	assertTrue (Var(static_cast<Poco::UInt8>(42)).convert<UTF16String>() == expected);
	assertTrue (Var(static_cast<Poco::Int64>(42)).convert<UTF16String>() == expected);
	assertTrue (Var(static_cast<Poco::UInt64>(42)).convert<UTF16String>() == expected);
	assertTrue (Var(42L).convert<UTF16String>() == expected);
	assertTrue (Var(42.0).convert<UTF16String>() == expected);
	assertTrue (Var(1.5f).convert<UTF16String>() == UnicodeConverter::to<UTF16String>(std::string("1.5")));
	assertTrue (Var(Number::SMALL).convert<UTF16String>() == UnicodeConverter::to<UTF16String>(std::string("32")));
}


void VarConversionTest::testUUIDConvertsToUUID()
{
	const Poco::UUID uuid("6ba7b810-9dad-11d1-80b4-00c04fd430c8");
	Poco::UUID converted;
	Var(uuid).convert(converted);
	assertTrue (converted == uuid);
}


void VarConversionTest::testTimeValuesKeepFractionalSeconds()
{
	assertTrue (Var(std::string("2024-01-01T10:00:00.750Z")).convert<Timestamp>() == DateTime(2024, 1, 1, 10, 0, 0, 750).timestamp());
	assertTrue (Var(std::string("2024-01-01T10:00:00.000250+01:00")).convert<DateTime>() == DateTime(2024, 1, 1, 9, 0, 0, 0, 250));

	assertEqual (std::string("1970-01-01T00:00:01.500000Z"), Var(Timestamp(1500000)).convert<std::string>());
	assertEqual (std::string("1970-01-01T00:00:01Z"), Var(Timestamp(1000000)).convert<std::string>());
	assertEqual (std::string("1969-12-31T23:59:59.999999Z"), Var(Timestamp(-1)).convert<std::string>());
	assertEqual (std::string("2024-01-02T03:04:05.000006Z"), Var(DateTime(2024, 1, 2, 3, 4, 5, 0, 6)).convert<std::string>());
	assertEqual (std::string("2024-01-02T03:04:05Z"), Var(DateTime(2024, 1, 2, 3, 4, 5)).convert<std::string>());

	const LocalDateTime local(3600, 2024, 1, 2, 3, 4, 5, 678, 0);
	const std::string localText = Var(local).convert<std::string>();
	assertEqual (std::string("2024-01-02T03:04:05.678000+01:00"), localText);
	const LocalDateTime parsed = Var(localText).convert<LocalDateTime>();
	assertTrue (parsed == local);
	assertEqual (3600, parsed.tzd());
}


void VarConversionTest::testBoolIsNotNumeric()
{
	const Var flag(true);
	assertTrue (flag.isBoolean());
	assertTrue (!flag.isInteger());
	assertTrue (!flag.isSigned());
	assertTrue (!flag.isNumeric());

	assertTrue (flag.convert<int>() == 1);
	assertTrue (Var(false).convert<double>() == 0.0);
	assertTrue (Var(2).convert<bool>());
	assertTrue (!Var(0.0).convert<bool>());
	assertTrue (Var(-0.5).convert<bool>());
}


void VarConversionTest::testStringToNumberIsConsistent()
{
	// As NumberParser, a thousand separator is accepted only between groups of three digits.
	const Var grouped(std::string("1,000"));
	assertTrue (grouped.convert<int>() == 1000);
	assertTrue (grouped.convert<Poco::Int64>() == 1000);
	assertTrue (grouped.convert<Poco::UInt64>() == 1000);
	assertTrue (grouped.convert<double>() == 1000.0);
	assertTrue (Var(UnicodeConverter::to<UTF16String>(std::string("1,000"))).convert<Poco::Int64>() == 1000);
	for (const char* pText: {"1,5", "1,0000"})
	{
		const Var separated(pText);
		assertTrue (throws<SyntaxException>([&separated] { return separated.convert<int>(); }));
		assertTrue (throws<SyntaxException>([&separated] { return separated.convert<Poco::Int64>(); }));
		assertTrue (throws<SyntaxException>([&separated] { return separated.convert<Poco::UInt64>(); }));
		assertTrue (throws<SyntaxException>([&separated] { return separated.convert<float>(); }));
		assertTrue (throws<SyntaxException>([&separated] { return separated.convert<double>(); }));
	}
	assertTrue (throws<SyntaxException>([] { return Var(UnicodeConverter::to<UTF16String>(std::string("1,5"))).convert<Poco::Int64>(); }));

	const Var big(std::string("5000000000"));
	assertTrue (big.convert<Poco::Int64>() == 5000000000LL);
	assertTrue (big.convert<Poco::UInt64>() == 5000000000ULL);
	assertTrue (big.convert<double>() == 5e9);
	if constexpr (sizeof(long) == sizeof(Poco::Int64))
	{
		assertTrue (static_cast<Poco::Int64>(big.convert<long>()) == 5000000000LL);
		assertTrue (static_cast<Poco::UInt64>(big.convert<unsigned long>()) == 5000000000ULL);
	}
	try { static_cast<void>(Var(std::string("300")).convert<Poco::Int8>()); fail("must throw"); }
	catch (RangeException&) {}

	// As NumberParser, white space is skipped before a number, after a number only if it is floating-point.
	assertTrue (Var(std::string(" 7")).convert<Poco::Int64>() == 7);
	assertTrue (Var(std::string(" 7")).convert<Poco::UInt8>() == 7);
	assertTrue (Var(std::string("7 ")).convert<double>() == 7.0);
	assertTrue (Var(std::string("7 ")).convert<float>() == 7.0f);
	assertTrue (throws<SyntaxException>([] { return Var(std::string("7 ")).convert<Poco::Int64>(); }));
	assertTrue (throws<SyntaxException>([] { return Var(std::string(" 7 ")).convert<Poco::UInt8>(); }));

	// As NumberParser, one '+' sign is accepted before every number.
	assertTrue (Var(std::string("+7")).convert<int>() == 7);
	assertTrue (Var(std::string("+7")).convert<Poco::Int64>() == 7);
	assertTrue (Var(std::string("+7")).convert<Poco::UInt64>() == 7);
	assertTrue (Var(std::string("+1.5")).convert<float>() == 1.5f);
	assertTrue (Var(std::string("+1.5")).convert<double>() == 1.5);
	assertTrue (throws<SyntaxException>([] { return Var(std::string("+-1.5")).convert<double>(); }));
}


void VarConversionTest::testStringToIntegerRange()
{
	assertTrue (Var(std::string("127")).convert<Poco::Int8>() == 127);
	assertTrue (Var(std::string("-128")).convert<Poco::Int8>() == -128);
	assertTrue (Var(std::string("2147483647")).convert<Poco::Int32>() == 2147483647);
	assertTrue (Var(std::string("-2147483648")).convert<Poco::Int32>() == std::numeric_limits<Poco::Int32>::min());
	assertTrue (Var(std::string("9223372036854775807")).convert<Poco::Int64>() == std::numeric_limits<Poco::Int64>::max());
	assertTrue (Var(std::string("-9223372036854775808")).convert<Poco::Int64>() == std::numeric_limits<Poco::Int64>::min());
	assertTrue (Var(std::string("18446744073709551615")).convert<Poco::UInt64>() == std::numeric_limits<Poco::UInt64>::max());
	assertTrue (Var(std::string("255")).convert<Poco::UInt8>() == 255);
	assertTrue (Var(std::string("-0")).convert<Poco::UInt8>() == 0);
	assertTrue (Var(std::string(" -0,000")).convert<Poco::UInt8>() == 0);
	assertTrue (Var(std::string("-0")).convert<Poco::UInt64>() == 0);
	assertTrue (Var(std::string("\t-0")).convert<Poco::UInt64>() == 0);

	assertTrue (throws<RangeException>([] { return Var(std::string("128")).convert<Poco::Int8>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-129")).convert<Poco::Int8>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("2147483648")).convert<Poco::Int32>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-2147483649")).convert<Poco::Int32>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("5000000000")).convert<Poco::Int32>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("9223372036854775808")).convert<Poco::Int64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-9223372036854775809")).convert<Poco::Int64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("99999999999999999999")).convert<Poco::Int64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string(" 99,999,999,999,999,999,999")).convert<Poco::Int64>(); }));
	assertTrue (throws<SyntaxException>([] { return Var(std::string("99,9999,999,999,999,999,999")).convert<Poco::Int64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("18446744073709551616")).convert<Poco::UInt64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-1")).convert<Poco::UInt64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-1")).convert<Poco::UInt8>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-99999999999999999999")).convert<Poco::UInt64>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("256")).convert<Poco::UInt8>(); }));

	for (const std::string text: {"1.5", "abc", "", " ", "-", "+", "1f", "1 2", "--1", "0x10", ",5", "-,5", ",99999999999999999999",
		"7 ", "99999999999999999999 ", "-99999999999999999999\t"})
	{
		const Var value(text);
		if (!throws<SyntaxException>([&] { return value.convert<Poco::Int32>(); }))
			failmsg("must throw SyntaxException: '" + text + "'");
		if (!throws<SyntaxException>([&] { return value.convert<Poco::UInt64>(); }))
			failmsg("must throw SyntaxException: '" + text + "'");
	}
}


void VarConversionTest::testInfinityConvertsToFloat()
{
	const double inf = std::numeric_limits<double>::infinity();
	assertTrue (Var(inf).convert<float>() == std::numeric_limits<float>::infinity());
	assertTrue (Var(-inf).convert<float>() == -std::numeric_limits<float>::infinity());
	assertTrue (std::isnan(Var(std::numeric_limits<double>::quiet_NaN()).convert<float>()));
	assertTrue (Var(std::numeric_limits<long double>::infinity()).convert<double>() == inf);
	try { static_cast<void>(Var(std::numeric_limits<double>::max()).convert<float>()); fail("must throw"); }
	catch (RangeException&) {}
}


void VarConversionTest::testEnumConvertsAsUnderlyingType()
{
	const Var big(Number::BIG);
	try { static_cast<void>(big.convert<char>()); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(big.convert<Poco::Int8>()); fail("must throw"); }
	catch (RangeException&) {}
	assertTrue (big.convert<Poco::Int16>() == 300);
	assertTrue (big.convert<float>() == 300.0f);
	assertTrue (big.convert<double>() == 300.0);
	assertTrue (big.isInteger());
	assertTrue (big.isSigned());

	try { static_cast<void>(Var(Number::INEXACT_IN_FLOAT).convert<float>()); fail("must throw"); }
	catch (RangeException&) {}
	assertTrue (Var(Number::INEXACT_IN_FLOAT).convert<double>() == 16777217.0);

	const Var letter(Letter::HIGH);
	assertTrue (letter.convert<Poco::Int32>() == 0xe9);
	assertTrue (letter.convert<std::string>() == "233");
	assertTrue (!letter.isSigned());
	assertTrue (Var(Letter::A).convert<char>() == 'A');
	assertTrue (Var(Number::MINUS_ONE).convert<std::string>() == "-1");
}


void VarConversionTest::testLongDouble()
{
	const Var value(1.5L);
	assertTrue (value.isNumeric());
	assertTrue (value.isSigned());
	assertTrue (!value.isInteger());
	assertTrue (value.extract<long double>() == 1.5L);
	assertTrue (value.convert<double>() == 1.5);
	assertTrue (value.convert<Poco::Int32>() == 1);
	assertEqual (std::string("1.5"), value.convert<std::string>());
	if constexpr (std::numeric_limits<long double>::max_exponent > std::numeric_limits<double>::max_exponent)
	{
		try { static_cast<void>(Var(std::numeric_limits<long double>::max()).convert<double>()); fail("must throw"); }
		catch (RangeException&) {}
	}
}


void VarConversionTest::testLongDoubleToString()
{
	const long double third = 1.0L / 3;
	const long double max = std::numeric_limits<long double>::max();
	assertEqual (std::string("0.1"), Var(0.1L).convert<std::string>());
	assertEqual (std::string("0.1"), Var::toString(Var(0.1L)));
	assertEqual (std::string("0"), Var::toString(Var(-0.0L)));
	// The notation is that of a double of the same magnitude.
	assertEqual (NumberFormatter::format(1e-5), Var(1e-5L).convert<std::string>());
	assertEqual (NumberFormatter::format(1e21), Var(1e21L).convert<std::string>());
	assertEqual (NumberFormatter::format(1e22), Var::toString(Var(1e22L)));
#ifdef POCO_HAVE_LONG_DOUBLE_CHARCONV
	if constexpr (std::numeric_limits<long double>::digits > std::numeric_limits<double>::digits)
	{
		if constexpr (std::numeric_limits<long double>::max_exponent10 > 400)
		{
			// Parsed at run time, as the literal would be out of range where long double is double.
			assertEqual (std::string("1e+400"), Var(std::strtold("1e400", nullptr)).convert<std::string>());
			assertEqual (std::string("-1.5e-400"), Var::toString(Var(std::strtold("-1.5e-400", nullptr))));
		}
		// The digits convert back to the same long double, also outside the range of double.
		for (const long double number: {third, -third, max, std::numeric_limits<long double>::denorm_min()})
		{
			const std::string text = Var(number).convert<std::string>();
			assertEqual (text, Var::toString(Var(number)));
			char* pEnd = nullptr;
			const long double parsed = std::strtold(text.c_str(), &pEnd);
			assertTrue (pEnd == text.c_str() + text.size());
			assertTrue (parsed == number);
		}
		return;
	}
#endif
	// Elsewhere a long double is converted through double.
	assertEqual (NumberFormatter::format(static_cast<double>(third)), Var(third).convert<std::string>());
	assertEqual (NumberFormatter::format(static_cast<double>(third)), Var::toString(Var(third)));
	if constexpr (std::numeric_limits<long double>::max_exponent > std::numeric_limits<double>::max_exponent)
	{
		assertTrue (throws<RangeException>([max] { return Var(max).convert<std::string>(); }));
		assertTrue (throws<RangeException>([max] { return Var::toString(Var(max)); }));
	}
	else
	{
		assertEqual (NumberFormatter::format(static_cast<double>(max)), Var(max).convert<std::string>());
	}
}


void VarConversionTest::testNumericConversionBoundaries()
{
	std::vector<std::string> errors;
	checkConversionsFrom<signed char>(errors);
	checkConversionsFrom<unsigned char>(errors);
	checkConversionsFrom<short>(errors);
	checkConversionsFrom<unsigned short>(errors);
	checkConversionsFrom<int>(errors);
	checkConversionsFrom<unsigned>(errors);
	checkConversionsFrom<long>(errors);
	checkConversionsFrom<unsigned long>(errors);
	checkConversionsFrom<long long>(errors);
	checkConversionsFrom<unsigned long long>(errors);
	checkConversionsFrom<float>(errors);
	checkConversionsFrom<double>(errors);
	checkConversionsFrom<long double>(errors);
	checkConversionsFrom<char>(errors);
	checkConversionsFrom<bool>(errors);
	if (!errors.empty())
		failmsg(std::to_string(errors.size()) + " conversions differ, the first: " + errors.front());
}


void VarConversionTest::testFloatingPointToIntegerTruncates()
{
	assertTrue (Var(-0.5).convert<Poco::UInt32>() == 0);
	assertTrue (Var(-0.9f).convert<Poco::UInt8>() == 0);
	assertTrue (Var(-128.5).convert<Poco::Int8>() == -128);
	assertTrue (Var(127.9).convert<Poco::Int8>() == 127);
	assertTrue (Var(255.9L).convert<Poco::UInt8>() == 255);
	assertTrue (throws<RangeException>([] { return Var(-1.0).convert<Poco::UInt32>(); }));
	assertTrue (throws<RangeException>([] { return Var(-129.0).convert<Poco::Int8>(); }));
	assertTrue (throws<RangeException>([] { return Var(128.0).convert<Poco::Int8>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::numeric_limits<double>::quiet_NaN()).convert<Poco::Int32>(); }));
}


void VarConversionTest::testLocalDateTimeConvertsToUTC()
{
	const DateTime utc(2024, 1, 1, 8);
	const Var local(LocalDateTime(7200, utc));
	assertTrue (local.convert<Timestamp>() == utc.timestamp());
	assertTrue (local.convert<DateTime>() == utc);
	assertTrue (local.convert<Poco::Int64>() == utc.timestamp().epochMicroseconds());
	assertTrue (local.convert<Poco::UInt64>() == static_cast<Poco::UInt64>(utc.timestamp().epochMicroseconds()));
	assertTrue (local == Var(utc));
	assertTrue (local == Var(utc.timestamp()));

	const Var str(std::string("2024-01-01T10:00:00+02:00"));
	assertTrue (Var(str.convert<LocalDateTime>()).convert<Timestamp>() == str.convert<Timestamp>());

	// The UTC time of the last hour of the year 9999 at -02:00 is in the year 10000.
	const Var late(LocalDateTime(-7200, DateTime(9999, 12, 31, 23), false));
	assertTrue (throws<RangeException>([&late] { return late.convert<DateTime>(); }));
	assertTrue (late.convert<Timestamp>() == DateTime(9999, 12, 31, 23).timestamp() + 2 * Timespan::HOURS);
}


void VarConversionTest::testTimeStringOutsideDateTimeRange()
{
	for (const std::string text: {"9999-12-31T23:59:59.5-23:00", "0000-01-01T00:00:00.5+23:00", "9999-12-31T23:59:59-23:00"})
	{
		const Var str(text);
		assertTrue (throws<RangeException>([&str] { return str.convert<DateTime>(); }));
		assertTrue (throws<RangeException>([&str] { return str.convert<Timestamp>(); }));
		assertTrue (throws<RangeException>([&str] { return str.convert<LocalDateTime>(); }));
		const Var utf16(UnicodeConverter::to<UTF16String>(text));
		assertTrue (throws<RangeException>([&utf16] { return utf16.convert<DateTime>(); }));
		assertTrue (throws<RangeException>([&utf16] { return utf16.convert<LocalDateTime>(); }));
	}

	assertTrue (Var(std::string("9999-12-31T22:59:59-01:00")).convert<DateTime>() == DateTime(9999, 12, 31, 23, 59, 59));
	assertTrue (Var(std::string("0000-01-01T01:00:00+01:00")).convert<DateTime>() == DateTime(0, 1, 1));
	assertTrue (Var(std::string("0000-01-01T01:00:00+01:00")).convert<LocalDateTime>().utc() == DateTime(0, 1, 1));
}


void VarConversionTest::testRangeExceptionMessages()
{
	const auto messageOf = [](auto conversion) -> std::string
	{
		try
		{
			conversion();
		}
		catch (RangeException& exc)
		{
			// Without the stack trace that a build with ENABLE_TRACE appends.
			return exc.message().substr(0, exc.message().find('\n'));
		}
		return "no RangeException";
	};

	assertEqual ("int value 300 does not fit into " + Poco::demangle<Poco::Int8>(),
		messageOf([] { return Var(300).convert<Poco::Int8>(); }));
	assertEqual ("int value -1 does not fit into " + Poco::demangle<Poco::UInt64>(),
		messageOf([] { return Var(-1).convert<Poco::UInt64>(); }));
	assertEqual (Poco::demangle<Poco::UInt64>() + " value 18446744073709551615 does not fit into " + Poco::demangle<Poco::Int64>(),
		messageOf([] { return Var(std::numeric_limits<Poco::UInt64>::max()).convert<Poco::Int64>(); }));
	// Floating-point values are formatted as NumberFormatter formats them, not with all digits of the fixed notation.
	assertEqual ("double value 1e+40 does not fit into float",
		messageOf([] { return Var(1e40).convert<float>(); }));
	assertEqual ("double value -15000000000 does not fit into int",
		messageOf([] { return Var(-1.5e10).convert<int>(); }));
	assertEqual ("float value 3e+10 does not fit into int",
		messageOf([] { return Var(3e10f).convert<int>(); }));
	assertEqual ("-9223372036854775808 - 1 is outside the ranges of Int64 and UInt64",
		messageOf([] { return Var(std::numeric_limits<Poco::Int64>::min()) - 1; }));
}


void VarConversionTest::testLocalTimeOutsideDateTimeRange()
{
#ifndef POCO_OS_FAMILY_WINDOWS
	// Windows cannot determine the local time zone of a time after the year 3000.
	const DateTime lastDateTime(9999, 12, 31, 23, 59, 59, 999, 999);
	const Timestamp last = lastDateTime.timestamp();
	// East of UTC, the local time of the last time of DateTime is in the year 10000.
	const bool isOutside = Timezone::utcOffset() + Timezone::dst(last) > 0;
	for (const Var& value: {Var(last.epochMicroseconds()), Var(lastDateTime), Var(last)})
	{
		if (isOutside)
		{
			assertTrue (throws<RangeException>([&] { return value.convert<LocalDateTime>(); }));
		}
		else
		{
			assertTrue (value.convert<LocalDateTime>().utc() == lastDateTime);
		}
	}
#endif
}


void VarConversionTest::testTimestampOutsideDateTimeRange()
{
	const Timestamp first = DateTime(0, 1, 1).timestamp();
	const Timestamp last = DateTime(9999, 12, 31, 23, 59, 59, 999, 999).timestamp();
	assertTrue (Var(first).convert<DateTime>() == DateTime(first));
	assertTrue (Var(last).convert<DateTime>() == DateTime(last));
	assertEqual ("9999-12-31T23:59:59.999999Z", Var(last).convert<std::string>());
	assertEqual ("1970-01-01T00:00:00Z", Var(Timestamp(0)).convert<std::string>());

	for (const Timestamp outside: {Timestamp(first.epochMicroseconds() - 1), Timestamp(last.epochMicroseconds() + 1),
		Timestamp(Timestamp::TIMEVAL_MAX), Timestamp(Timestamp::TIMEVAL_MIN)})
	{
		const Var value(outside);
		assertTrue (throws<RangeException>([&] { return value.convert<DateTime>(); }));
		assertTrue (throws<RangeException>([&] { return value.convert<LocalDateTime>(); }));
		assertTrue (throws<RangeException>([&] { return value.convert<std::string>(); }));
		assertTrue (throws<RangeException>([&] { return Var::toString(value); }));
		assertTrue (value.convert<Timestamp>() == outside);
	}
}


void VarConversionTest::testFloatMaxConvertsBackFromString()
{
	const std::string text = Var(std::numeric_limits<float>::max()).convert<std::string>();
	assertTrue (Var(text).convert<float>() == std::numeric_limits<float>::max());
	assertTrue (Var(std::string("3.4028235e38")).convert<float>() == std::numeric_limits<float>::max());
	assertTrue (Var(std::string("-3.4028235e38")).convert<float>() == -std::numeric_limits<float>::max());
	assertTrue (Var(UnicodeConverter::to<UTF16String>(text)).convert<float>() == std::numeric_limits<float>::max());
	assertTrue (Var(std::string("1.5")).convert<float>() == 1.5f);
	assertTrue (Var(std::string("1e-50")).convert<float>() == 0.0f);
	assertTrue (throws<RangeException>([] { return Var(std::string("3.5e38")).convert<float>(); }));
	assertTrue (throws<RangeException>([] { return Var(std::string("-1e39")).convert<float>(); }));
	assertTrue (throws<SyntaxException>([] { return Var(std::string("1e400")).convert<float>(); }));
	assertTrue (throws<SyntaxException>([] { return Var(std::string("abc")).convert<float>(); }));
}


void VarConversionTest::testOtherValuesConvertToUTF16String()
{
	const auto utf16 = [](const std::string& text) { return UnicodeConverter::to<UTF16String>(text); };
	assertTrue (Var(true).convert<UTF16String>() == utf16("true"));
	assertTrue (Var('a').convert<UTF16String>() == utf16("a"));
	const DateTime dateTime(2026, 12, 1, 10, 20, 30);
	assertTrue (Var(dateTime).convert<UTF16String>() == utf16("2026-12-01T10:20:30Z"));
	assertTrue (Var(dateTime.timestamp()).convert<UTF16String>() == utf16("2026-12-01T10:20:30Z"));
	const LocalDateTime localDateTime(3600, dateTime);
	assertTrue (Var(localDateTime).convert<UTF16String>() == utf16(Var(localDateTime).convert<std::string>()));
	const UUID uuid("6ba7b810-9dad-11d1-80b4-00c04fd430c8");
	assertTrue (Var(uuid).convert<UTF16String>() == utf16("6ba7b810-9dad-11d1-80b4-00c04fd430c8"));
	assertTrue (throws<BadCastException>([] { return Var(Dummy(1)).convert<UTF16String>(); }));
}


void VarConversionTest::testBlankStringIsNotANumber()
{
	for (const std::string text: {"", " ", "\t", " \n "})
	{
		const Var value(text);
		if (!throws<SyntaxException>([&] { return value.convert<double>(); }))
			failmsg("must throw SyntaxException: '" + text + "'");
		if (!throws<SyntaxException>([&] { return value.convert<float>(); }))
			failmsg("must throw SyntaxException: '" + text + "'");
		if (!throws<SyntaxException>([&] { return Var(UnicodeConverter::to<UTF16String>(text)).convert<double>(); }))
			failmsg("must throw SyntaxException: '" + text + "'");
	}
}


void VarConversionTest::testNonFiniteTextConverts()
{
	// The texts that a Var gives an infinity and a NaN convert back to floating-point numbers.
	constexpr double INF = std::numeric_limits<double>::infinity();
	assertTrue (std::isnan(Var("nan").convert<double>()));
	assertTrue (std::isnan(Var("nan").convert<float>()));
	assertTrue (Var("inf").convert<double>() == INF);
	assertTrue (Var("-inf").convert<double>() == -INF);
	assertTrue (Var("inf").convert<float>() == std::numeric_limits<float>::infinity());
	assertTrue (Var("-inf").convert<float>() == -std::numeric_limits<float>::infinity());
	assertTrue (Var(UnicodeConverter::to<UTF16String>("-inf")).convert<double>() == -INF);

	// Only these texts: no other spelling, and no integer.
	for (const std::string text: {"-nan", "+inf", "infinity", "Inf", "NaN", " inf", "inf "})
	{
		if (!throws<SyntaxException>([&text] { return Var(text).convert<double>(); }))
			failmsg("must throw SyntaxException: '" + text + "'");
	}
	assertTrue (throws<SyntaxException>([] { return Var("inf").convert<int>(); }));
	assertTrue (throws<SyntaxException>([] { return Var("nan").convert<Poco::Int64>(); }));
}


void VarConversionTest::setUp()
{
}


void VarConversionTest::tearDown()
{
}


CppUnit::Test* VarConversionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("VarConversionTest");

	CppUnit_addTest(pSuite, VarConversionTest, testInt8);
	CppUnit_addTest(pSuite, VarConversionTest, testInt16);
	CppUnit_addTest(pSuite, VarConversionTest, testInt32);
	CppUnit_addTest(pSuite, VarConversionTest, testInt64);
	CppUnit_addTest(pSuite, VarConversionTest, testUInt8);
	CppUnit_addTest(pSuite, VarConversionTest, testUInt16);
	CppUnit_addTest(pSuite, VarConversionTest, testUInt32);
	CppUnit_addTest(pSuite, VarConversionTest, testUInt64);
	CppUnit_addTest(pSuite, VarConversionTest, testBool);
	CppUnit_addTest(pSuite, VarConversionTest, testChar);
	CppUnit_addTest(pSuite, VarConversionTest, testFloat);
	CppUnit_addTest(pSuite, VarConversionTest, testDouble);
	CppUnit_addTest(pSuite, VarConversionTest, testLong);
	CppUnit_addTest(pSuite, VarConversionTest, testULong);
	CppUnit_addTest(pSuite, VarConversionTest, testLongLong);
	CppUnit_addTest(pSuite, VarConversionTest, testULongLong);
	CppUnit_addTest(pSuite, VarConversionTest, testString);
	CppUnit_addTest(pSuite, VarConversionTest, testConversionOperator);
	CppUnit_addTest(pSuite, VarConversionTest, testLimitsInt);
	CppUnit_addTest(pSuite, VarConversionTest, testLimitsFloat);
	CppUnit_addTest(pSuite, VarConversionTest, testEnumType);
	CppUnit_addTest(pSuite, VarConversionTest, testLongConvertsAtItsWidth);
	CppUnit_addTest(pSuite, VarConversionTest, testIntegerToFloatingPointIsExact);
	CppUnit_addTest(pSuite, VarConversionTest, testStringToTimeUsesZoneOffset);
	CppUnit_addTest(pSuite, VarConversionTest, testEmptyUTF16StringIsFalse);
	CppUnit_addTest(pSuite, VarConversionTest, testEpochMicrosecondsOutsideDateTimeRange);
	CppUnit_addTest(pSuite, VarConversionTest, testEveryIntegerTypeConvertsToTimeValues);
	CppUnit_addTest(pSuite, VarConversionTest, testNegativeEpochToUnsigned);
	CppUnit_addTest(pSuite, VarConversionTest, testIsArrayOnlyForContainers);
	CppUnit_addTest(pSuite, VarConversionTest, testCharConvertsAsUnsignedByte);
	CppUnit_addTest(pSuite, VarConversionTest, testNumbersConvertToUTF16String);
	CppUnit_addTest(pSuite, VarConversionTest, testUUIDConvertsToUUID);
	CppUnit_addTest(pSuite, VarConversionTest, testTimeValuesKeepFractionalSeconds);
	CppUnit_addTest(pSuite, VarConversionTest, testBoolIsNotNumeric);
	CppUnit_addTest(pSuite, VarConversionTest, testStringToNumberIsConsistent);
	CppUnit_addTest(pSuite, VarConversionTest, testStringToIntegerRange);
	CppUnit_addTest(pSuite, VarConversionTest, testInfinityConvertsToFloat);
	CppUnit_addTest(pSuite, VarConversionTest, testEnumConvertsAsUnderlyingType);
	CppUnit_addTest(pSuite, VarConversionTest, testLongDouble);
	CppUnit_addTest(pSuite, VarConversionTest, testLongDoubleToString);
	CppUnit_addTest(pSuite, VarConversionTest, testNumericConversionBoundaries);
	CppUnit_addTest(pSuite, VarConversionTest, testFloatingPointToIntegerTruncates);
	CppUnit_addTest(pSuite, VarConversionTest, testLocalDateTimeConvertsToUTC);
	CppUnit_addTest(pSuite, VarConversionTest, testTimeStringOutsideDateTimeRange);
	CppUnit_addTest(pSuite, VarConversionTest, testRangeExceptionMessages);
	CppUnit_addTest(pSuite, VarConversionTest, testLocalTimeOutsideDateTimeRange);
	CppUnit_addTest(pSuite, VarConversionTest, testTimestampOutsideDateTimeRange);
	CppUnit_addTest(pSuite, VarConversionTest, testFloatMaxConvertsBackFromString);
	CppUnit_addTest(pSuite, VarConversionTest, testOtherValuesConvertToUTF16String);
	CppUnit_addTest(pSuite, VarConversionTest, testBlankStringIsNotANumber);
	CppUnit_addTest(pSuite, VarConversionTest, testNonFiniteTextConverts);

	return pSuite;
}
