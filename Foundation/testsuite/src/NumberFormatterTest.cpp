//
// NumberFormatterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "NumberFormatterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/NumberFormatter.h"
#include <limits>
#include <sstream>
#include <string>


using Poco::NumberFormatter;
using Poco::Int64;
using Poco::UInt64;


template <typename T>
concept IsAcceptedByFormatHexWithBool = requires(T value) { Poco::NumberFormatter::formatHex(value, true); };


NumberFormatterTest::NumberFormatterTest(const std::string& name): CppUnit::TestCase(name)
{
}


NumberFormatterTest::~NumberFormatterTest() = default;


void NumberFormatterTest::testFormat()
{
	assertTrue (NumberFormatter::format(123) == "123");
	assertTrue (NumberFormatter::format(-123) == "-123");
	assertTrue (NumberFormatter::format(-123, 5) == " -123");

	assertTrue (NumberFormatter::format(static_cast<unsigned>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<unsigned>(123), 5) == "  123");
	assertTrue (NumberFormatter::format0(static_cast<unsigned>(123), 5) == "00123");

	assertTrue (NumberFormatter::format(static_cast<long>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<long>(-123)) == "-123");
	assertTrue (NumberFormatter::format(static_cast<long>(-123), 5) == " -123");

	assertTrue (NumberFormatter::format(static_cast<unsigned long>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<unsigned long>(123), 5) == "  123");

	assertTrue (NumberFormatter::format(123) == "123");
	assertTrue (NumberFormatter::format(-123) == "-123");
	assertTrue (NumberFormatter::format(-123, 5) == " -123");

#if defined(POCO_HAVE_INT64)
	assertTrue (NumberFormatter::format(static_cast<Int64>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<Int64>(-123)) == "-123");
	assertTrue (NumberFormatter::format(static_cast<Int64>(-123), 5) == " -123");

	assertTrue (NumberFormatter::format(static_cast<UInt64>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<UInt64>(123), 5) == "  123");
#if defined(POCO_LONG_IS_64_BIT)
	assertTrue (NumberFormatter::format(static_cast<long long>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<long long>(-123)) == "-123");
	assertTrue (NumberFormatter::format(static_cast<long long>(-123), 5) == " -123");

	assertTrue (NumberFormatter::format(static_cast<unsigned long long>(123)) == "123");
	assertTrue (NumberFormatter::format(static_cast<unsigned long long>(123), 5) == "  123");
#endif
#endif

	if (sizeof(void*) == 4)
	{
		assertTrue (NumberFormatter::format(reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x12345678))) ==
			"12345678");
	}
	else
	{
		assertTrue (NumberFormatter::format(reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x12345678))) ==
			"0000000012345678");
	}
}


void NumberFormatterTest::testFormat0()
{
	assertTrue (NumberFormatter::format0(123, 5) == "00123");
	assertTrue (NumberFormatter::format0(-123, 5) == "-0123");
	assertTrue (NumberFormatter::format0(static_cast<long>(123), 5) == "00123");
	assertTrue (NumberFormatter::format0(static_cast<long>(-123), 5) == "-0123");
	assertTrue (NumberFormatter::format0(static_cast<unsigned long>(123), 5) == "00123");

#if defined(POCO_HAVE_INT64)
	assertTrue (NumberFormatter::format0(static_cast<Int64>(123), 5) == "00123");
	assertTrue (NumberFormatter::format0(static_cast<Int64>(-123), 5) == "-0123");
	assertTrue (NumberFormatter::format0(static_cast<UInt64>(123), 5) == "00123");
#if defined(POCO_LONG_IS_64_BIT)
	assertTrue (NumberFormatter::format0(static_cast<long long>(123), 5) == "00123");
	assertTrue (NumberFormatter::format0(static_cast<long long>(-123), 5) == "-0123");
	assertTrue (NumberFormatter::format0(static_cast<unsigned long long>(123), 5) == "00123");
#endif
#endif
}


void NumberFormatterTest::testFormatBool()
{
	assertTrue (NumberFormatter::format(true, NumberFormatter::FMT_TRUE_FALSE) == "true");
	assertTrue (NumberFormatter::format(false, NumberFormatter::FMT_TRUE_FALSE) == "false");
	assertTrue (NumberFormatter::format(true, NumberFormatter::FMT_YES_NO) == "yes");
	assertTrue (NumberFormatter::format(false, NumberFormatter::FMT_YES_NO) == "no");
	assertTrue (NumberFormatter::format(true, NumberFormatter::FMT_ON_OFF) == "on");
	assertTrue (NumberFormatter::format(false, NumberFormatter::FMT_ON_OFF) == "off");
}


void NumberFormatterTest::testFormatHex()
{
	using Opt = NumberFormatter::Options;

	assertTrue (NumberFormatter::formatHex(0x12) == "12");
	assertTrue (NumberFormatter::formatHex(0xab) == "AB");
	assertTrue (NumberFormatter::formatHex(0xab, Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(0x12, 4) == "0012");
	assertTrue (NumberFormatter::formatHex(0xab, 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(0xab, 4, Opt::HEX_LOWERCASE) == "00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), 4, Opt::HEX_LOWERCASE) == "00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<long>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), 4) == "00AB");

	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), 4, Opt::HEX_LOWERCASE) == "00ab");

#if defined(POCO_HAVE_INT64)
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), 4, Opt::HEX_LOWERCASE) == "00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), 4, Opt::HEX_LOWERCASE) == "00ab");
#if defined(POCO_LONG_IS_64_BIT)
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), 4, Opt::HEX_LOWERCASE) == "00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0x12)) == "12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab)) == "AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), Opt::HEX_LOWERCASE) == "ab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0x12), 4) == "0012");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), 4) == "00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), 4, Opt::HEX_LOWERCASE) == "00ab");
#endif
#endif

	// formatHex(value, true) must not compile: it would format with a width of 1 and no prefix.
	static_assert(!IsAcceptedByFormatHexWithBool<int>);
	static_assert(!IsAcceptedByFormatHexWithBool<unsigned>);
	static_assert(!IsAcceptedByFormatHexWithBool<Int64>);
	static_assert(!IsAcceptedByFormatHexWithBool<UInt64>);

	assertTrue (NumberFormatter::formatHex(0x12, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(0xab, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(0xab, Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(0x12, 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(0xab, 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(0xab, 4, Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(0x12, 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(0xab, 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(0xab, 6, Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab),
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), 4,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<long>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), 4, Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<long>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab),
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), 4,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");

#if defined(POCO_HAVE_INT64)
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), 4,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<Int64>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), 4,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<UInt64>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");
#if defined(POCO_LONG_IS_64_BIT)
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab),
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), 4,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<long long>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");

	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0x12), Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab),
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0x12), 4, Opt::HEX_PREFIX) == "0x12");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), 4, Opt::HEX_PREFIX) == "0xAB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), 4,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0xab");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0x12), 6, Opt::HEX_PREFIX) == "0x0012");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), 6, Opt::HEX_PREFIX) == "0x00AB");
	assertTrue (NumberFormatter::formatHex(static_cast<unsigned long long>(0xab), 6,
		Opt::HEX_PREFIX | Opt::HEX_LOWERCASE) == "0x00ab");
#endif
#endif
}


void NumberFormatterTest::testFormatFloat()
{
	assertTrue (NumberFormatter::format(1.0f) == "1");
	assertTrue (NumberFormatter::format(1.23f) == "1.23");
	assertTrue (NumberFormatter::format(-1.23f) == "-1.23");
	assertTrue (NumberFormatter::format(0.1f) == "0.1");
	assertTrue (NumberFormatter::format(-0.1f) == "-0.1");
	assertTrue (NumberFormatter::format(1.23) == "1.23");
	assertTrue (NumberFormatter::format(-1.23) == "-1.23");
	assertTrue (NumberFormatter::format(1.0) == "1");
	assertTrue (NumberFormatter::format(-1.0) == "-1");
	assertTrue (NumberFormatter::format(0.1) == "0.1");
	assertTrue (NumberFormatter::format(-0.1) == "-0.1");

	int decDigits = std::numeric_limits<double>::digits10;
	std::ostringstream ostr;
	ostr << "0." << std::string(decDigits - 1, '0') << '1';
	assertTrue (NumberFormatter::format(1 / std::pow(10., decDigits)) == ostr.str());

	ostr.str("");
	ostr << "1e-" << decDigits + 1;
	std::string str (ostr.str());
	std::string str1 (NumberFormatter::format(1 / std::pow(10., decDigits + 1)));
	assertTrue (NumberFormatter::format(1 / std::pow(10., decDigits + 1)) == ostr.str());

	assertTrue (NumberFormatter::format(12.25) == "12.25");
	assertTrue (NumberFormatter::format(12.25, 4) == "12.2500");
	assertTrue (NumberFormatter::format(12.25, 8, 4) == " 12.2500");

	assertTrue (NumberFormatter::format(12.45f, 2) == "12.45");

	assertTrue (NumberFormatter::format(-12.25) == "-12.25");
	assertTrue (NumberFormatter::format(-12.25, 4) == "-12.2500");
	assertTrue (NumberFormatter::format(-12.25, 10, 4) == "  -12.2500");
	assertTrue (NumberFormatter::format(-12.25, 10, 2) == "    -12.25");
	assertTrue (NumberFormatter::format(-12.25, 10, 1) == "     -12.3");

	assertTrue (NumberFormatter::format(50.0, 3) == "50.000");
	assertTrue (NumberFormatter::format(50.0f, 3) == "50.000");
	assertTrue (NumberFormatter::format(50.123, 3) == "50.123");
	assertTrue (NumberFormatter::format(50.123f, 3) == "50.123");
	assertTrue (NumberFormatter::format(50.123, 0) == "50");
	assertTrue (NumberFormatter::format(50.123f, 0) == "50");
	assertTrue (NumberFormatter::format(50.546, 0) == "51");
	assertTrue (NumberFormatter::format(50.546f, 0) == "51");
	assertTrue (NumberFormatter::format(50.546f, 2) == "50.55");

#ifdef POCO_HAS_FLOAT_CHARCONV
	assertEqual ("2147483648", NumberFormatter::format(2147483648.0f));
	assertEqual ("12345678901234568", NumberFormatter::format(12345678901234568.0));
#else
	assertEqual ("2.1474836e+9", NumberFormatter::format(2147483648.0f));
	assertEqual ("1.2345678901234568e+16", NumberFormatter::format(12345678901234568.0));
#endif
	assertEqual ("1.8446744073709552e+19", NumberFormatter::format(18446744073709551616.0));
	assertEqual ("-1.8446744073709552e+19", NumberFormatter::format(-18446744073709551616.0));

	assertEqual ("0", NumberFormatter::format(-0.0));
	assertEqual ("0", NumberFormatter::format(-0.0f));
	assertEqual ("0.00", NumberFormatter::format(-0.0, 2));
	assertEqual ("0.00", NumberFormatter::format(-0.0f, 2));
	assertEqual ("  0.00", NumberFormatter::format(-0.0, 6, 2));
	assertEqual ("-0.00", NumberFormatter::format(-0.001, 2));
	assertEqual ("-0.00", NumberFormatter::format(-0.001f, 2));

	try
	{
		static_cast<void>(Poco::NumberFormatter::format(0.1, -1));
		fail ("NumberFormatter::format() must throw on negative precision");
	}
	catch(Poco::InvalidArgumentException&){}

	try
	{
		static_cast<void>(Poco::NumberFormatter::format(0.1, 2, -1));
		fail ("NumberFormatter::format() must throw on negative precision");
	}
	catch(Poco::InvalidArgumentException&){}
}


void NumberFormatterTest::testFormatFloatRounding()
{
	// The binary value of each tie is slightly closer to zero, for example 1.00499999999999989 for 1.005.
	assertEqual ("1.01", NumberFormatter::format(1.005, 2));
	assertEqual ("2.68", NumberFormatter::format(2.675, 2));
	assertEqual ("0.29", NumberFormatter::format(0.285, 2));
	assertEqual ("-1.01", NumberFormatter::format(-1.005, 2));
	assertEqual ("1.01", NumberFormatter::format(1.005f, 2));
	assertEqual ("2.68", NumberFormatter::format(2.675f, 2));
	assertEqual ("-1.01", NumberFormatter::format(-1.005f, 2));
	assertEqual ("1.00", NumberFormatter::format(1.00499, 2));

	assertEqual ("10.00", NumberFormatter::format(9.995, 2));
	assertEqual ("-10.00", NumberFormatter::format(-9.995, 2));
	assertEqual ("1.00", NumberFormatter::format(0.995, 2));
	assertEqual ("1.00", NumberFormatter::format(0.995f, 2));
	assertEqual ("1.10", NumberFormatter::format(1.095, 2));

	assertEqual ("1", NumberFormatter::format(0.5, 0));
	assertEqual ("3", NumberFormatter::format(2.5, 0));
	assertEqual ("-3", NumberFormatter::format(-2.5f, 0));
	assertEqual ("10", NumberFormatter::format(9.5, 0));
	assertEqual ("0", NumberFormatter::format(0.49999999999999994, 0));

	assertEqual ("0.1000000000", NumberFormatter::format(0.1f, 10));
	assertEqual ("0.10000000000000000000", NumberFormatter::format(0.1, 20));

	assertEqual ("    1.01", NumberFormatter::format(1.005, 8, 2));
	assertEqual ("  -10.00", NumberFormatter::format(-9.995f, 8, 2));
	assertEqual ("    3", NumberFormatter::format(2.7, 5, 0));
	assertEqual ("   -3", NumberFormatter::format(-2.5f, 5, 0));
	assertEqual ("    2", NumberFormatter::format(2.4, 5, 0));

	std::string s;
	NumberFormatter::append(s, 1.005, 2);
	NumberFormatter::append(s, 2.675f, 2);
	NumberFormatter::append(s, 0.285, 6, 2);
	NumberFormatter::append(s, 9.995f, 6, 2);
	NumberFormatter::append(s, 9.5, 3, 0);
	assertEqual ("1.012.68  0.29 10.00 10", s);
}


void NumberFormatterTest::testFormatFloatLength()
{
	constexpr int MAX_LENGTH = NumberFormatter::NF_MAX_FLT_STRING_LEN - 1;
	const std::string longest = "1.5" + std::string(MAX_LENGTH - 3, '0');
	assertEqual (longest, NumberFormatter::format(1.5, MAX_LENGTH - 2));
	assertEqual (longest, NumberFormatter::format(1.5f, MAX_LENGTH - 2));
	assertEqual ("-" + longest.substr(0, MAX_LENGTH - 1), NumberFormatter::format(-1.5, MAX_LENGTH - 3));
	assertEqual ("2." + std::string(MAX_LENGTH - 2, '0'), NumberFormatter::format(2.0, MAX_LENGTH - 2));

	for (const int precision: {MAX_LENGTH - 1, MAX_LENGTH, MAX_LENGTH + 1, MAX_LENGTH + 2, std::numeric_limits<int>::max()})
	{
		assertEqual ("", NumberFormatter::format(1.5, precision));
		assertEqual ("", NumberFormatter::format(2.0f, precision));
		assertEqual ("", NumberFormatter::format(1.5, 5, precision));
		std::string s;
		NumberFormatter::append(s, 1.5, precision);
		NumberFormatter::append(s, 1.5f, 5, precision);
		assertEqual ("", s);
	}
	assertEqual ("", NumberFormatter::format(-1.5, MAX_LENGTH - 2));
	assertEqual ("", NumberFormatter::format(9.96, MAX_LENGTH - 1));
}


void NumberFormatterTest::testAppend()
{
	std::string s;
	NumberFormatter::append(s, 123);
	assertTrue (s == "123");
	s.erase();
	NumberFormatter::append(s, 123, 4);
	assertTrue (s == " 123");
	s.erase();
	NumberFormatter::append0(s, 123, 5);
	assertTrue (s == "00123");
	s.erase();
	NumberFormatter::appendHex(s, 0xDEAD);
	assertTrue (s == "DEAD");
	s.erase();
	NumberFormatter::appendHex(s, 0xDEAD, 6);
	assertTrue (s == "00DEAD");
	s.erase();
	NumberFormatter::append(s, 123u);
	assertTrue (s == "123");
	s.erase();
	NumberFormatter::append(s, 123u, 4);
	assertTrue (s == " 123");
	s.erase();
	NumberFormatter::append0(s, 123u, 5);
	assertTrue (s == "00123");


	s.erase();
	NumberFormatter::append(s, 123.4);
	assertTrue (s == "123.4");
	s.erase();
	NumberFormatter::append(s, 123.4567, 2);
	assertTrue (s == "123.46");
	s.erase();
	NumberFormatter::append(s, 123.4567, 10, 5);
	assertTrue (s == " 123.45670");
	s.erase();
	NumberFormatter::append(s, 123., 2);
	assertTrue (s == "123.00");
	s.erase();
	NumberFormatter::append(s, static_cast<double>(1234567), 2);
	assertTrue (s == "1234567.00");
	s.erase();
	NumberFormatter::append(s, 1234567.0, 10, 1);
	assertTrue (s == " 1234567.0");
}


void NumberFormatterTest::setUp()
{
}


void NumberFormatterTest::tearDown()
{
}


CppUnit::Test* NumberFormatterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("NumberFormatterTest");

	CppUnit_addTest(pSuite, NumberFormatterTest, testFormat);
	CppUnit_addTest(pSuite, NumberFormatterTest, testFormat0);
	CppUnit_addTest(pSuite, NumberFormatterTest, testFormatBool);
	CppUnit_addTest(pSuite, NumberFormatterTest, testFormatHex);
	CppUnit_addTest(pSuite, NumberFormatterTest, testFormatFloat);
	CppUnit_addTest(pSuite, NumberFormatterTest, testFormatFloatRounding);
	CppUnit_addTest(pSuite, NumberFormatterTest, testFormatFloatLength);
	CppUnit_addTest(pSuite, NumberFormatterTest, testAppend);

	return pSuite;
}
