//
// NumberParserTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "NumberParserTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/Types.h"
#include "Poco/Format.h"
#include "Poco/MemoryStream.h"
#include "Poco/Stopwatch.h"
#include <iostream>
#include <iomanip>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>


using Poco::NumberParser;
using Poco::NumberFormatter;
using Poco::SyntaxException;
using Poco::Int8;
using Poco::UInt8;
using Poco::Int16;
using Poco::UInt16;
using Poco::Int32;
using Poco::UInt32;
#if defined(POCO_HAVE_INT64)
using Poco::Int64;
using Poco::UInt64;
#endif
using Poco::format;
using Poco::decimalSeparator;
using Poco::thousandSeparator;


namespace {


class NumericLocale
	/// Sets LC_NUMERIC to the first of the given locales that is available and
	/// restores the previous one when it is destroyed.
{
public:
	explicit NumericLocale(std::initializer_list<const char*> names);
	~NumericLocale();

	NumericLocale() = delete;
	NumericLocale(const NumericLocale&) = delete;
	NumericLocale& operator = (const NumericLocale&) = delete;

	[[nodiscard]] bool isSet() const;
		/// Returns true if one of the locales was set.

private:
	std::string _previous;
	bool _set = false;
};


NumericLocale::NumericLocale(std::initializer_list<const char*> names):
	_previous(std::setlocale(LC_NUMERIC, nullptr))
{
	for (const char* name: names)
	{
		if (std::setlocale(LC_NUMERIC, name) != nullptr)
		{
			_set = true;
			break;
		}
	}
}


NumericLocale::~NumericLocale()
{
	std::setlocale(LC_NUMERIC, _previous.c_str());
}


bool NumericLocale::isSet() const
{
	return _set;
}


} // namespace


NumberParserTest::NumberParserTest(const std::string& name): CppUnit::TestCase(name)
{
}


NumberParserTest::~NumberParserTest() = default;


void NumberParserTest::testParse()
{
	std::string sep(".,");

	for (const char ts: sep)
	{
		assertEqual (NumberParser::parse("123"), 123);
		assertEqual (NumberParser::parse(format("123%c456", ts), ts), 123456);
		assertEqual (NumberParser::parse(format("1%c234%c567", ts, ts), ts), 1234567);
	}

	assertTrue (NumberParser::parse("+123") == 123);
	assertTrue (NumberParser::parse("-123") == -123);
	assertTrue (NumberParser::parse("0") == 0);
	assertTrue (NumberParser::parse("000") == 0);
	assertTrue (NumberParser::parse("0123") == 123);
	assertTrue (NumberParser::parse("+0123") == 123);
	assertTrue (NumberParser::parse("-0123") == -123);
	assertTrue (NumberParser::parseUnsigned("123") == 123);
	assertTrue (NumberParser::parseHex("12AB") == 0x12ab);
	assertTrue (NumberParser::parseHex("0x12AB") == 0x12ab);
	assertTrue (NumberParser::parseHex("0X12AB") == 0x12ab);
	assertTrue (NumberParser::parseHex("00") == 0);
	assertTrue (NumberParser::parseOct("123") == 0123);
	assertTrue (NumberParser::parseOct("0123") == 0123);
	assertTrue (NumberParser::parseOct("0") == 0);
	assertTrue (NumberParser::parseOct("000") == 0);

	assertTrue (NumberParser::parseBool("0") == false);
	assertTrue (NumberParser::parseBool("FALSE") == false);
	assertTrue (NumberParser::parseBool("no") == false);
	assertTrue (NumberParser::parseBool("1") == true);
	assertTrue (NumberParser::parseBool("True") == true);
	assertTrue (NumberParser::parseBool("YeS") == true);

#if defined(POCO_HAVE_INT64)
	assertTrue (NumberParser::parse64("123") == 123);
	assertTrue (NumberParser::parse64("-123") == -123);
	assertTrue (NumberParser::parse64("0123") == 123);
	assertTrue (NumberParser::parse64("-0123") == -123);
	assertTrue (NumberParser::parseUnsigned64("123") == 123);
	assertTrue (NumberParser::parseHex64("12AB") == 0x12ab);
	assertTrue (NumberParser::parseOct64("123") == 0123);
	assertTrue (NumberParser::parseOct64("0123") == 0123);
#endif

	unsigned int u;
	assertFalse (NumberParser::tryParseHex("1,000", u));

	int i;
	assertTrue (NumberParser::tryParse("1,000", i));

#ifndef POCO_NO_FPENVIRONMENT
	for (const char ts: sep)
	{
		for (const char dp: sep)
		{
			if (ts == dp) continue;

			assertEqualDelta(1.0, NumberParser::parseFloat(format("1", dp), dp, ts), 0.01);
			assertEqualDelta(0.0, NumberParser::parseFloat(format("0%c0", dp), dp, ts), 0.01);
			assertEqualDelta(0., NumberParser::parseFloat(format("0%c0", dp), dp, ts), 0.01);
			assertEqualDelta(.0, NumberParser::parseFloat(format("0%c0", dp), dp, ts), 0.01);
			assertEqualDelta(12.34, NumberParser::parseFloat(format("12%c34", dp), dp, ts), 0.01);
			assertEqualDelta(12.34, NumberParser::parseFloat(format("12%c34f", dp), dp, ts), 0.01);
			assertEqualDelta(12.34, NumberParser::parseFloat(format("12%c34", dp), dp, ts), 0.01);
			assertEqualDelta(-12.34, NumberParser::parseFloat(format("-12%c34", dp), dp, ts), 0.01);
			assertEqualDelta(.34, NumberParser::parseFloat(format("%c34", dp), dp, ts), 0.01);
			assertEqualDelta(-.34, NumberParser::parseFloat(format("-%c34", dp), dp, ts), 0.01);
			assertEqualDelta(12., NumberParser::parseFloat(format("12%c", dp), dp, ts), 0.01);
			assertEqualDelta(-12., NumberParser::parseFloat(format("-12%c", dp), dp, ts), 0.01);
			assertEqualDelta(12, NumberParser::parseFloat("12", dp, ts), 0.01);
			assertEqualDelta(-12, NumberParser::parseFloat("-12", dp, ts), 0.01);
			assertEqualDelta(12.34, NumberParser::parseFloat(format("12%c3456789012345678901234567890", dp), dp, ts), 0.01);

			assertEqualDelta(1234.3456789, NumberParser::parseFloat(format("1%c234%c3456789012345678901234567890", ts, dp), dp, ts), 0.00000001);
			assertEqualDelta(12345.3456789, NumberParser::parseFloat(format("12%c345%c3456789012345678901234567890", ts, dp), dp, ts), 0.00000001);
			assertEqualDelta(123456.3456789, NumberParser::parseFloat(format("123%c456%c3456789012345678901234567890", ts, dp), dp, ts), 0.00000001);
			assertEqualDelta(1234567.3456789, NumberParser::parseFloat(format("1%c234%c567%c3456789012345678901234567890", ts, ts, dp), dp, ts), 0.00000001);
			assertEqualDelta(12345678.3456789, NumberParser::parseFloat(format("12%c345%c678%c3456789012345678901234567890", ts, ts, dp), dp, ts), 0.00000001);
			assertEqualDelta(123456789.3456789, NumberParser::parseFloat(format("123%c456%c789%c3456789012345678901234567890", ts, ts, dp), dp, ts), 0.00000001);

			if ((std::numeric_limits<double>::max() / 10) < 1.23456e10)
				fail ("test value larger than max value for this platform");
			else
			{
				double d = 1.234e100;
				assertEqualDelta(d, NumberParser::parseFloat(format("1%c234e100", dp), dp, ts), 0.01);
				assertEqualDelta(d, NumberParser::parseFloat(format("1%c234E+100", dp), dp, ts), 0.01);

				d = 1.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("1%c234E-100", dp), dp, ts), 0.01);

				d = -1.234e100;
				assertEqualDelta(d, NumberParser::parseFloat(format("-1%c234e+100", dp), dp, ts), 0.01);
				assertEqualDelta(d, NumberParser::parseFloat(format("-1%c234E100", dp), dp, ts), 0.01);

				d = 1234.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("1%c234%c234e-100", ts, dp), dp, ts), 0.01);
				d = 12345.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("12%c345%c234e-100", ts, dp), dp, ts), 0.01);
				d = 123456.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("123%c456%c234e-100", ts, dp), dp, ts), 0.01);

				d = -1234.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("-1%c234%c234e-100", ts, dp), dp, ts), 0.01);
				d = -12345.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("-12%c345%c234e-100", ts, dp), dp, ts), 0.01);
				d = -123456.234e-100;
				assertEqualDelta(d, NumberParser::parseFloat(format("-123%c456%c234e-100", ts, dp), dp, ts), 0.01);
			}

			double d = 12.34e-10;
			assertEqualDelta(d, NumberParser::parseFloat(format("12%c34e-10", dp), dp, ts), 0.01);
			assertEqualDelta(-12.34, NumberParser::parseFloat(format("-12%c34", dp), dp, ts), 0.01);

			assertEqualDelta(12.34, NumberParser::parseFloat(format("12%c34", dp), dp, ts), 0.01);
		}
	}
#endif // POCO_NO_FPENVIRONMENT
}


void NumberParserTest::testLimits()
{
	assertTrue (testUpperLimit<Int8>());
	assertTrue (testLowerLimit<Int8>());
	assertTrue (testUpperLimit<UInt8>());
	assertTrue (testUpperLimit<Int16>());
	assertTrue (testLowerLimit<Int16>());
	assertTrue (testUpperLimit<UInt16>());
	assertTrue (testUpperLimit<Int32>());
	assertTrue (testLowerLimit<Int32>());
	assertTrue (testUpperLimit<UInt32>());

#if defined(POCO_HAVE_INT64)
	assertTrue (testUpperLimit64<Int64>());
	assertTrue (testLowerLimit64<Int64>());
	assertTrue (testUpperLimit64<UInt64>());
#endif

	Poco::Int64 val1, val2;
	// smallest 64-bit int is actually -9223372036854775808
	// but the sign and number are parsed as two tokens,
	// resulting in compiler warning, for explanation see
	// https://gcc.gnu.org/bugzilla/show_bug.cgi?id=52661
	assertTrue (NumberParser::tryParse64("-9223372036854775807", val1));
	assertTrue (NumberParser::tryParse64("9223372036854775807", val2));
	assertTrue (val1 == -9223372036854775807LL);
	assertTrue (val2 == 9223372036854775807LL);
	int i;
	assertFalse (NumberParser::tryParse("-9223372036854775807", i));
	assertFalse (NumberParser::tryParse("9223372036854775807", i));
}


void NumberParserTest::testParseError()
{
	char dp = decimalSeparator();
	if (dp == 0) dp = '.';
	char ts = thousandSeparator();
	if (ts == 0) ts = ',';
	assertTrue (dp != ts);

	try
	{
		static_cast<void>(NumberParser::parse(""));
		static_cast<void>(NumberParser::parseBool(""));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parse(" "));
		static_cast<void>(NumberParser::parseBool(" "));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	// Leading whitespace is accepted (stripped before parsing)
	{
		int ws = 0;
		assertTrue(NumberParser::tryParse(" 123", ws));
		assertEqual(123, ws);
	}

	try
	{
		static_cast<void>(NumberParser::parse("1 1"));
		static_cast<void>(NumberParser::parseBool(""));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parse("asd"));
		static_cast<void>(NumberParser::parseBool("asd"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseUnsigned("a123"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parse("+-123"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseUnsigned("-123"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseHex("z23"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseHex("23z"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

#if defined(POCO_HAVE_INT64)

	try
	{
		static_cast<void>(NumberParser::parse64("1.5"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid integer: '1.5'", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parse64("asd"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseUnsigned64(""));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseHex64("zaz"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseHex64("12345z"));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

	try
	{
		static_cast<void>(NumberParser::parseHex64(format("123%c45", ts)));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }

#endif // POCO_HAVE_INT64

#ifndef POCO_NO_FPENVIRONMENT
	try
	{
		static_cast<void>(NumberParser::parseFloat(format("a12%c3", dp)));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }
#endif // POCO_NO_FPENVIRONMENT

	try
	{
		const char test[] = { static_cast<char>(-23), static_cast<char>(-108), static_cast<char>(-103),
			static_cast<char>(-24), static_cast<char>(-81), static_cast<char>(-81), 0 };
		static_cast<void>(Poco::NumberParser::parse(test));
		failmsg("must throw SyntaxException");
	} catch (SyntaxException&) { }
}


void NumberParserTest::testParseErrorMessages()
{
	const std::string OCTAL_MESSAGE = "Not a valid octal integer: '9'";

	try
	{
		static_cast<void>(NumberParser::parse("2x "));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid integer: '2x '", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parse(""));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid integer: ''", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseUnsigned(" "));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid unsigned integer: ' '", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseHex("xyz"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid hexadecimal integer: 'xyz'", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseOct("9"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual(OCTAL_MESSAGE, e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseFloat("abc"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid floating-point number: 'abc'", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseBool("maybe"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid bool number: 'maybe'", e.message());
	}

#if defined(POCO_HAVE_INT64)

	try
	{
		static_cast<void>(NumberParser::parseUnsigned64("-1"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid unsigned integer: '-1'", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseHex64("g1"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual("Not a valid hexadecimal integer: 'g1'", e.message());
	}

	try
	{
		static_cast<void>(NumberParser::parseOct64("9"));
		failmsg("must throw SyntaxException");
	}
	catch (SyntaxException& e)
	{
		assertMessageEqual(OCTAL_MESSAGE, e.message());
	}

#endif // POCO_HAVE_INT64
}


void NumberParserTest::testWhiteSpaceAroundNumbers()
{
	assertEqual (-7, NumberParser::parse("\t-7"));
	assertEqual (1000, NumberParser::parse(" 1,000"));
	assertEqual (7u, NumberParser::parseUnsigned(" 7"));
	assertEqual (0x1Fu, NumberParser::parseHex(" 0x1F"));
	assertEqual (017u, NumberParser::parseOct(" 17"));
#if defined(POCO_HAVE_INT64)
	assertTrue (NumberParser::parse64(" -5000000000") == -5000000000LL);
	assertTrue (NumberParser::parseUnsigned64(" 5000000000") == 5000000000ULL);
	assertTrue (NumberParser::parseHex64(" 0X1F") == 0x1F);
	assertTrue (NumberParser::parseOct64(" 17") == 017);
#endif
#ifndef POCO_NO_FPENVIRONMENT
	assertEqual (1.5, NumberParser::parseFloat(" 1.5 "));
	double d = 0;
	assertFalse (NumberParser::tryParseFloat(" ", d));
	assertFalse (NumberParser::tryParseFloat(" \t\n", d));
	assertFalse (NumberParser::tryParseFloat(" , ", d));
	assertTrue (std::isnan(Poco::strToDouble(" ")));
	assertTrue (std::isnan(Poco::strToFloat("")));
#endif

	int i = 0;
	assertFalse (NumberParser::tryParse("7 ", i));
	assertFalse (NumberParser::tryParse(" 1,000 ", i));
	assertFalse (NumberParser::tryParse("1 1", i));
	assertFalse (NumberParser::tryParse("- 7", i));
	assertFalse (NumberParser::tryParse(" ", i));
	unsigned u = 0;
	assertFalse (NumberParser::tryParseUnsigned("7\n", u));
	assertFalse (NumberParser::tryParseHex("1F ", u));
	assertFalse (NumberParser::tryParseHex("0x 1F", u));
	assertFalse (NumberParser::tryParseHex("0x ", u));
	assertFalse (NumberParser::tryParseOct("17\t", u));
	assertFalse (NumberParser::tryParseOct("1 7", u));
#if defined(POCO_HAVE_INT64)
	Int64 i64 = 0;
	assertFalse (NumberParser::tryParse64("-5000000000 ", i64));
	UInt64 u64 = 0;
	assertFalse (NumberParser::tryParseUnsigned64("5000000000 ", u64));
	assertFalse (NumberParser::tryParseHex64("0X1F ", u64));
	assertFalse (NumberParser::tryParseOct64("17 ", u64));
#endif
	bool b = false;
	assertFalse (NumberParser::tryParseBool("1 ", b));
}


void NumberParserTest::testInvalidIntegerKeepsValue()
{
	int i = 5;
	assertFalse (NumberParser::tryParse("12ab", i));
	assertFalse (NumberParser::tryParse("-7x", i));
	assertFalse (NumberParser::tryParse("1,23", i));
	assertFalse (NumberParser::tryParse("2147483648", i));
	assertFalse (NumberParser::tryParse("2,147,483,648", i));
	assertEqual (5, i);
	unsigned u = 5;
	assertFalse (NumberParser::tryParseUnsigned("12ab", u));
	assertFalse (NumberParser::tryParseHex("12xy", u));
	assertFalse (NumberParser::tryParseOct("178", u));
	assertEqual (5u, u);
#if defined(POCO_HAVE_INT64)
	Int64 i64 = 5;
	assertFalse (NumberParser::tryParse64("-5000000000x", i64));
	assertTrue (i64 == 5);
	UInt64 u64 = 5;
	assertFalse (NumberParser::tryParseUnsigned64("5000000000x", u64));
	assertFalse (NumberParser::tryParseHex64("12xy", u64));
	assertFalse (NumberParser::tryParseOct64("178", u64));
	assertTrue (u64 == 5);
#endif
}


void NumberParserTest::testAcceptedInput()
{
#if defined(POCO_HAVE_INT64) && !defined(POCO_NO_FPENVIRONMENT)
	// accepted has one character for each of tryParse(), tryParseUnsigned(), tryParse64(), tryParseUnsigned64(),
	// tryParseHex(), tryParseHex64(), tryParseOct(), tryParseOct64(), tryParseFloat() and tryParseBool():
	// 'y' if it accepts the input, '-' if it rejects it.
	// Every input that is accepted was accepted before on every platform, except a '+' sign before
	// a floating-point number ("+1", "+1.5", "+0" for tryParseFloat()), which was accepted only
	// where double-conversion parses the number.
	struct Case
	{
		std::string input;
		std::string accepted;
	};
	const Case cases[] =
	{
		{"",                     "----------"},
		{" ",                    "----------"},
		{"\t",                   "----------"},
		{"1",                    "yyyyyyyyyy"},
		{" 1",                   "yyyyyyyyyy"},
		{"1 ",                   "--------y-"},
		{" 1 ",                  "--------y-"},
		{"\t1\n",                "--------y-"},
		{"\v1",                  "yyyyyyyyyy"},
		{"1\v",                  "--------y-"},
		{"+1",                   "yyyyyyyyyy"},
		{"-1",                   "y-y-----yy"},
		{" +1",                  "yyyyyyyyyy"},
		{"+ 1",                  "----------"},
		{"- 1",                  "----------"},
		{"+-1",                  "----------"},
		{"-+1",                  "----------"},
		{"+",                    "----------"},
		{"-",                    "----------"},
		{"1,000",                "yyyy----yy"},
		{"1,0,0",                "----------"},
		{",1",                   "----------"},
		{"1,",                   "----------"},
		{",",                    "----------"},
		{"1.000",                "--------y-"},
		{"1 000",                "----------"},
		{"0x1F",                 "----yy----"},
		{"0X1f",                 "----yy----"},
		{"1F",                   "----yy----"},
		{"1f",                   "----yy--y-"},
		{" 0x1F",                "----yy----"},
		{"0x1F ",                "----------"},
		{"0x",                   "----------"},
		{"0x 1F",                "----------"},
		{"-0x1",                 "----------"},
		{"+0x1",                 "----------"},
		{"010",                  "yyyyyyyyyy"},
		{"8",                    "yyyyyy--yy"},
		{"-7",                   "y-y-----yy"},
		{"1.5",                  "--------y-"},
		{"1.5f",                 "--------y-"},
		{"1.5F",                 "----------"},
		{"1.5 ",                 "--------y-"},
		{" 1.5",                 "--------y-"},
		{"+1.5",                 "--------y-"},
		{" +1.5 ",               "--------y-"},
		{"+ 1.5",                "----------"},
		{"++1.5",                "----------"},
		{"+-1.5",                "----------"},
		{"-+1.5",                "----------"},
		{"-1.5",                 "--------y-"},
		{"1e3",                  "----yy--y-"},
		{".5",                   "--------y-"},
		{"5.",                   "--------y-"},
		{"1,234.5",              "--------y-"},
		{"12,345,678",           "yyyy----yy"},
		{"-1,000",               "y-y-----yy"},
		{"999,999,999,999",      "--yy----y-"},
		{"1,234.5e3",            "--------y-"},
		{"1,000e3",              "--------y-"},
		{"1,5",                  "----------"},
		{"1,0000",               "----------"},
		{"10,00",                "----------"},
		{",100",                 "----------"},
		{"100,",                 "----------"},
		{"1,,000",               "----------"},
		{"1.000,5",              "----------"},
		{"1.5,0",                "----------"},
		{"1e1,0",                "----------"},
		{"1.5ff",                "----------"},
		{"1f5",                  "----yy----"},
		{"f",                    "----yy----"},
		{"1.f",                  "--------y-"},
		{"inf",                  "----------"},
		{"nan",                  "----------"},
		{"1.5e400",              "----------"},
		{"1e-400",               "--------y-"},
		{"-0",                   "y-y-----yy"},
		{"+0",                   "yyyyyyyyyy"},
		{"true",                 "---------y"},
		{"off",                  "---------y"},
		{" true",                "----------"},
		{"true ",                "----------"},
		{"TRUE",                 "---------y"},
		{"12a",                  "----yy----"},
		{"1_000",                "----------"},
		{"18446744073709551615", "---y----y-"},
		{"18446744073709551616", "--------y-"},
		{"-9223372036854775808", "--y-----y-"},
		{"9223372036854775808",  "---y----y-"},
		{"4294967296",           "--yy-y--y-"},
		{"-2147483649",          "--y-----y-"},
	};
	for (const auto& [input, accepted]: cases)
	{
		int i = 0;
		unsigned u = 0;
		Int64 i64 = 0;
		UInt64 u64 = 0;
		double d = 0;
		bool b = false;
		const bool results[] =
		{
			NumberParser::tryParse(input, i),
			NumberParser::tryParseUnsigned(input, u),
			NumberParser::tryParse64(input, i64),
			NumberParser::tryParseUnsigned64(input, u64),
			NumberParser::tryParseHex(input, u),
			NumberParser::tryParseHex64(input, u64),
			NumberParser::tryParseOct(input, u),
			NumberParser::tryParseOct64(input, u64),
			NumberParser::tryParseFloat(input, d),
			NumberParser::tryParseBool(input, b)
		};
		std::string actual;
		for (const bool result: results) actual += result ? 'y' : '-';
		// The input is part of both sides, so that a failure names it.
		assertEqual ("'" + input + "' " + accepted, "'" + input + "' " + actual);
	}

	// The same rules with '.' as the thousand separator and ',' as the decimal separator:
	// one character for each of tryParse(), tryParseUnsigned(), tryParse64(), tryParseUnsigned64()
	// and tryParseFloat().
	const Case customSeparatorCases[] =
	{
		{"1.000",                "yyyyy"},
		{"12.345.678",           "yyyyy"},
		{"-1.000",               "y-y-y"},
		{"1.234,5",              "----y"},
		{"1,5",                  "----y"},
		{"1.5",                  "-----"},
		{"1.0000",               "-----"},
		{".100",                 "-----"},
		{"1.,5",                 "-----"},
		{"1,000.5",              "-----"},
	};
	for (const auto& [input, accepted]: customSeparatorCases)
	{
		int i = 0;
		unsigned u = 0;
		Int64 i64 = 0;
		UInt64 u64 = 0;
		double d = 0;
		const bool results[] =
		{
			NumberParser::tryParse(input, i, '.'),
			NumberParser::tryParseUnsigned(input, u, '.'),
			NumberParser::tryParse64(input, i64, '.'),
			NumberParser::tryParseUnsigned64(input, u64, '.'),
			NumberParser::tryParseFloat(input, d, ',', '.')
		};
		std::string actual;
		for (const bool result: results) actual += result ? 'y' : '-';
		assertEqual ("'" + input + "' " + accepted, "'" + input + "' " + actual);
	}

	assertEqual (12345678, NumberParser::parse("12,345,678"));
	assertTrue (NumberParser::parse64("-999,999,999,999") == -999999999999LL);
	assertEqual (1234500.0, NumberParser::parseFloat("1,234.5e3"));
	assertEqual (1234.5, NumberParser::parseFloat("1.234,5", ',', '.'));
#endif
}


void NumberParserTest::testFloatSuffix()
{
#ifndef POCO_NO_FPENVIRONMENT
	assertEqual (1.5, NumberParser::parseFloat("1.5f"));
	assertEqual (-0.5, NumberParser::parseFloat(" -0.5f "));
	assertEqual (1000.0, NumberParser::parseFloat("1e3f"));
	assertEqual (2.0, NumberParser::parseFloat("2f"));
	assertEqual (1.0, NumberParser::parseFloat("1.f"));
	assertEqual (1.5, NumberParser::parseFloat("1,5f", ',', '.'));

	double d = 0;
	assertFalse (NumberParser::tryParseFloat("1f5", d));
	assertFalse (NumberParser::tryParseFloat("f1", d));
	assertFalse (NumberParser::tryParseFloat("1.2ff", d));
	assertFalse (NumberParser::tryParseFloat("1.5 f", d));
	assertFalse (NumberParser::tryParseFloat("1.5fF", d));
	assertFalse (NumberParser::tryParseFloat("1.5F", d));
	assertFalse (NumberParser::tryParseFloat("f", d));
	assertFalse (NumberParser::tryParseFloat("inf", d));
#endif

	int i = 0;
	assertFalse (NumberParser::tryParse("7f", i));
	unsigned u = 0;
	assertFalse (NumberParser::tryParseUnsigned("7f", u));
	assertFalse (NumberParser::tryParseOct("7f", u));
	assertEqual (0x7Fu, NumberParser::parseHex("7f"));
#if defined(POCO_HAVE_INT64)
	Int64 i64 = 0;
	assertFalse (NumberParser::tryParse64("7f", i64));
	UInt64 u64 = 0;
	assertFalse (NumberParser::tryParseUnsigned64("7F", u64));
#endif
}


void NumberParserTest::testFloatSignAndRange()
{
#ifndef POCO_NO_FPENVIRONMENT
	double d = 0;
	assertTrue (NumberParser::tryParseFloat("+1.5", d));
	assertEqual (1.5, d);
	assertTrue (NumberParser::tryParseFloat(" +1.5 ", d));
	assertEqual (1.5, d);
	assertEqual (1.5, Poco::strToDouble("+1.5"));
	assertEqual (1.5f, Poco::strToFloat(" +1.5"));
	assertTrue (std::isnan(Poco::strToDouble("+ 1.5")));
	assertTrue (std::isnan(Poco::strToDouble("+")));
	assertFalse (NumberParser::tryParseFloat("+-1.5", d));
	assertFalse (NumberParser::tryParseFloat("-+1.5", d));
	assertFalse (NumberParser::tryParseFloat("++1.5", d));
	assertFalse (NumberParser::tryParseFloat("+", d));

	d = NumberParser::parseFloat("1.5e-400");
	assertTrue (d == 0 && !std::signbit(d));
	d = NumberParser::parseFloat("-1.5e-400");
	assertTrue (d == 0 && std::signbit(d));
	assertFalse (NumberParser::tryParseFloat("1.5e400", d));
	assertFalse (NumberParser::tryParseFloat("-1.5e400", d));

	float f = 1;
	assertTrue (Poco::strToFloat("1e-50", f));
	assertTrue (f == 0 && !std::signbit(f));
	assertFalse (Poco::strToFloat("1e40", f));
	assertTrue (std::isinf(Poco::strToFloat("-1e40")));
#endif
}


void NumberParserTest::testFloatRangeIgnoresLocale()
{
#ifndef POCO_NO_FPENVIRONMENT
	// The names with a hyphen are the Windows names.
	const NumericLocale locale({"de_DE.UTF-8", "en_DK.UTF-8", "fr_FR.UTF-8", "de_DE.utf8", "en_DK.utf8", "de-DE", "fr-FR"});
	if (!locale.isSet() || std::string(std::localeconv()->decimal_point) != ",")
	{
		warnmsg("no locale with a decimal comma is available, skipping test");
		return;
	}
	double d = 1;
	assertFalse (NumberParser::tryParseFloat("1.5e400", d));
	assertFalse (NumberParser::tryParseFloat("-1.5e400", d));
	assertTrue (NumberParser::tryParseFloat("1.5e-400", d));
	assertTrue (d == 0);
	assertEqual (1.5, NumberParser::parseFloat("1.5"));
#endif
}


void NumberParserTest::setUp()
{
}


void NumberParserTest::tearDown()
{
}


CppUnit::Test* NumberParserTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("NumberParserTest");

	CppUnit_addTest(pSuite, NumberParserTest, testParse);
	CppUnit_addTest(pSuite, NumberParserTest, testLimits);
	CppUnit_addTest(pSuite, NumberParserTest, testParseError);
	CppUnit_addTest(pSuite, NumberParserTest, testParseErrorMessages);
	CppUnit_addTest(pSuite, NumberParserTest, testWhiteSpaceAroundNumbers);
	CppUnit_addTest(pSuite, NumberParserTest, testInvalidIntegerKeepsValue);
	CppUnit_addTest(pSuite, NumberParserTest, testAcceptedInput);
	CppUnit_addTest(pSuite, NumberParserTest, testFloatSuffix);
	CppUnit_addTest(pSuite, NumberParserTest, testFloatSignAndRange);
	CppUnit_addTest(pSuite, NumberParserTest, testFloatRangeIgnoresLocale);

	return pSuite;
}
