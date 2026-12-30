//
// DecimalParserTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DecimalParserTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/DecimalParser.h"
#include "Poco/Types.h"
#include <algorithm>
#include <string_view>


using Poco::BSON::Impl::DecimalParser;


namespace {


struct ValueCase
	// A text and the bits DecimalParser::parse() gives for it.
{
	int line;
	std::string_view text;
	Poco::UInt64 low;
	Poco::UInt64 high;
};


struct ErrorCase
	// A text that DecimalParser::parse() rejects, and how.
{
	int line;
	std::string_view text;
	DecimalParser::Error error;
};


[[nodiscard]] constexpr bool parsesTo(const ValueCase& expected)
{
	const DecimalParser::Result result = DecimalParser::parse(expected.text);
	return result.error == DecimalParser::Error::NONE && result.low == expected.low && result.high == expected.high;
}


[[nodiscard]] constexpr bool rejects(const ErrorCase& expected)
{
	const DecimalParser::Result result = DecimalParser::parse(expected.text);
	return result.error == expected.error && result.low == 0 && result.high == 0;
}


constexpr ValueCase FINITE_VALUES[] = {
	{__LINE__, "1.5", 0x000000000000000F, 0x303E000000000000},
	{__LINE__, "-0.001", 0x0000000000000001, 0xB03A000000000000},
	{__LINE__, "+12345.6789", 0x00000000075BCD15, 0x3038000000000000},
	{__LINE__, "17.", 0x0000000000000011, 0x3040000000000000},
	{__LINE__, ".5", 0x0000000000000005, 0x303E000000000000},
	{__LINE__, "0", 0x0000000000000000, 0x3040000000000000},
	{__LINE__, "-0", 0x0000000000000000, 0xB040000000000000},
	{__LINE__, "000.000", 0x0000000000000000, 0x303A000000000000},
	{__LINE__, "9999999999999999999999999999999999", 0x378D8E63FFFFFFFF, 0x3041ED09BEAD87C0},
	{__LINE__, "-1234567890123456789012345678901234E-10", 0xDE825CD07E96AFF2, 0xB02C3CDE6FFF9732},
	{__LINE__, "1e3", 0x0000000000000001, 0x3046000000000000},
};


constexpr ValueCase SPECIAL_VALUES[] = {
	{__LINE__, "NaN", 0, 0x7C00000000000000},
	{__LINE__, "nAn", 0, 0x7C00000000000000},
	{__LINE__, "-NaN", 0, 0xFC00000000000000},
	{__LINE__, "+nan", 0, 0x7C00000000000000},
	{__LINE__, "inf", 0, 0x7800000000000000},
	{__LINE__, "Infinity", 0, 0x7800000000000000},
	{__LINE__, "+infiniTY", 0, 0x7800000000000000},
	{__LINE__, "-INF", 0, 0xF800000000000000},
	{__LINE__, "-Infinity", 0, 0xF800000000000000},
};


constexpr ValueCase EXPONENT_LIMITS[] = {
	{__LINE__, "1E-6176", 0x0000000000000001, 0x0000000000000000},
	{__LINE__, "-1E-6176", 0x0000000000000001, 0x8000000000000000},
	{__LINE__, "1E-6144", 0x0000000000000001, 0x0040000000000000},
	{__LINE__, "1E+6111", 0x0000000000000001, 0x5FFE000000000000},
	{__LINE__, "9999999999999999999999999999999999E+6111", 0x378D8E63FFFFFFFF, 0x5FFFED09BEAD87C0},
};


constexpr ValueCase CLAMPED_EXPONENTS[] = {
	{__LINE__, "1E+6112", 0x000000000000000A, 0x5FFE000000000000},
	{__LINE__, "1E+6144", 0x38C15B0A00000000, 0x5FFE314DC6448D93},
	{__LINE__, "0E+8000", 0x0000000000000000, 0x5FFE000000000000},
	{__LINE__, "0E+2147483647", 0x0000000000000000, 0x5FFE000000000000},
	{__LINE__, "0E+99999999999999999999999", 0x0000000000000000, 0x5FFE000000000000},
	{__LINE__, "0E-8000", 0x0000000000000000, 0x0000000000000000},
	{__LINE__, "-0E-8000", 0x0000000000000000, 0x8000000000000000},
	{__LINE__, "10E-6177", 0x0000000000000001, 0x0000000000000000},
	{__LINE__, "0.10E-6175", 0x0000000000000001, 0x0000000000000000},
};


constexpr ValueCase TRAILING_ZEROS_REMOVED[] = {
	{__LINE__, "1.1111111111111111111111111111123450", 0x77F348B5C71C7699, 0x2FFE36C831A180DC},
	{__LINE__, "12345678901234567890123456789012340.0", 0xDE825CD07E96AFF2, 0x30423CDE6FFF9732},
	{__LINE__, ".100000000000000000000000000000000000000000000000000000000000", 0x38C15B0A00000000, 0x2FFC314DC6448D93},
};


constexpr ErrorCase INEXACT_VALUES[] = {
	{__LINE__, "1.11111111111111111111111111111234549", DecimalParser::Error::TOO_MANY_DIGITS},
	{__LINE__, "100000000000000000000000000000000000000000000000000000000001", DecimalParser::Error::TOO_MANY_DIGITS},
	{__LINE__, "1E-6177", DecimalParser::Error::EXPONENT_TOO_SMALL},
	{__LINE__, "-11E-6177", DecimalParser::Error::EXPONENT_TOO_SMALL},
	{__LINE__, "1E-99999999999999999999999", DecimalParser::Error::EXPONENT_TOO_SMALL},
};


constexpr ErrorCase TOO_LARGE_VALUES[] = {
	{__LINE__, "7e10000", DecimalParser::Error::VALUE_TOO_LARGE},
	{__LINE__, "-7e10000", DecimalParser::Error::VALUE_TOO_LARGE},
	{__LINE__, "1E+6145", DecimalParser::Error::VALUE_TOO_LARGE},
	{__LINE__, "10E+6144", DecimalParser::Error::VALUE_TOO_LARGE},
	{__LINE__, "1E+99999999999999999999999", DecimalParser::Error::VALUE_TOO_LARGE},
};


constexpr ErrorCase SYNTAX_ERRORS[] = {
	{__LINE__, "", DecimalParser::Error::EMPTY},
	{__LINE__, "-", DecimalParser::Error::MISSING_DIGITS},
	{__LINE__, "NaNs", DecimalParser::Error::JUNK_AFTER_NAN},
	{__LINE__, "Infin", DecimalParser::Error::JUNK_AFTER_INFINITY},
	{__LINE__, "1.2.3", DecimalParser::Error::MULTIPLE_POINTS},
	{__LINE__, "Na", DecimalParser::Error::INVALID_CHARACTER},
	{__LINE__, " 1", DecimalParser::Error::INVALID_CHARACTER},
	{__LINE__, "+.e5", DecimalParser::Error::NO_DIGITS},
	{__LINE__, "1E+", DecimalParser::Error::MISSING_EXPONENT_DIGITS},
	{__LINE__, "1E5.5", DecimalParser::Error::INVALID_EXPONENT},
};


static_assert(std::ranges::all_of(FINITE_VALUES, parsesTo), "DecimalParser::parse() parses finite values at compile time");
static_assert(std::ranges::all_of(SPECIAL_VALUES, parsesTo), "DecimalParser::parse() parses special values at compile time");
static_assert(std::ranges::all_of(EXPONENT_LIMITS, parsesTo), "DecimalParser::parse() parses the exponent limits at compile time");
static_assert(std::ranges::all_of(CLAMPED_EXPONENTS, parsesTo), "DecimalParser::parse() clamps exponents at compile time");
static_assert(std::ranges::all_of(TRAILING_ZEROS_REMOVED, parsesTo), "DecimalParser::parse() removes trailing zeros at compile time");
static_assert(std::ranges::all_of(INEXACT_VALUES, rejects), "DecimalParser::parse() rejects inexact values at compile time");
static_assert(std::ranges::all_of(TOO_LARGE_VALUES, rejects), "DecimalParser::parse() rejects too large values at compile time");
static_assert(std::ranges::all_of(SYNTAX_ERRORS, rejects), "DecimalParser::parse() rejects syntax errors at compile time");


} // namespace


DecimalParserTest::DecimalParserTest(const std::string& name): CppUnit::TestCase(name)
{
}


DecimalParserTest::~DecimalParserTest() = default;


void DecimalParserTest::setUp()
{
}


void DecimalParserTest::tearDown()
{
}


void DecimalParserTest::testFiniteValues()
{
	for (const ValueCase& valueCase: FINITE_VALUES)
		loop_1_assert(valueCase.line, parsesTo(valueCase));
}


void DecimalParserTest::testSpecialValues()
{
	for (const ValueCase& valueCase: SPECIAL_VALUES)
		loop_1_assert(valueCase.line, parsesTo(valueCase));
}


void DecimalParserTest::testExponentLimits()
{
	for (const ValueCase& valueCase: EXPONENT_LIMITS)
		loop_1_assert(valueCase.line, parsesTo(valueCase));
}


void DecimalParserTest::testClampedExponent()
{
	for (const ValueCase& valueCase: CLAMPED_EXPONENTS)
		loop_1_assert(valueCase.line, parsesTo(valueCase));
}


void DecimalParserTest::testTrailingZerosRemoved()
{
	for (const ValueCase& valueCase: TRAILING_ZEROS_REMOVED)
		loop_1_assert(valueCase.line, parsesTo(valueCase));
}


void DecimalParserTest::testInexact()
{
	for (const ErrorCase& errorCase: INEXACT_VALUES)
		loop_1_assert(errorCase.line, rejects(errorCase));
}


void DecimalParserTest::testTooLarge()
{
	for (const ErrorCase& errorCase: TOO_LARGE_VALUES)
		loop_1_assert(errorCase.line, rejects(errorCase));
}


void DecimalParserTest::testSyntaxErrors()
{
	for (const ErrorCase& errorCase: SYNTAX_ERRORS)
		loop_1_assert(errorCase.line, rejects(errorCase));
}


CppUnit::Test* DecimalParserTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("DecimalParserTest");

	CppUnit_addTest(pSuite, DecimalParserTest, testFiniteValues);
	CppUnit_addTest(pSuite, DecimalParserTest, testSpecialValues);
	CppUnit_addTest(pSuite, DecimalParserTest, testExponentLimits);
	CppUnit_addTest(pSuite, DecimalParserTest, testClampedExponent);
	CppUnit_addTest(pSuite, DecimalParserTest, testTrailingZerosRemoved);
	CppUnit_addTest(pSuite, DecimalParserTest, testInexact);
	CppUnit_addTest(pSuite, DecimalParserTest, testTooLarge);
	CppUnit_addTest(pSuite, DecimalParserTest, testSyntaxErrors);

	return pSuite;
}
