//
// VarJSONTest.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarJSONTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "VarJSONTest.h"
#include "VarTestSupport.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Pair.h"
#include "Poco/Thread.h"
#include "Poco/Types.h"
#include "Poco/UTFString.h"
#include "Poco/UnicodeConverter.h"
#include <list>
#include <deque>
#include <atomic>
#include <memory>
#include <limits>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>


using namespace Poco;
using namespace Poco::Dynamic;
using namespace VarTestSupport;


VarJSONTest::VarJSONTest(const std::string& rName): CppUnit::TestCase(rName)
{
}


VarJSONTest::~VarJSONTest() = default;


void VarJSONTest::testArrayToString()
{
	const std::string s1("string");
	constexpr Poco::Int8 s2(23);
	std::vector<Var> s16;
	s16.push_back(s1);
	s16.push_back(s2);
	const Var a1(s16);
	const std::string res = a1.convert<std::string>();
	const std::string expected("[ \"string\", 23 ]");
	assertTrue (res == expected);
}


void VarJSONTest::testArrayToStringEscape()
{
	const std::string s1("\"quoted string\"");
	constexpr Poco::Int8 s2(23);
	std::vector<Var> s16;
	s16.push_back(s1);
	s16.push_back(s2);
	const Var a1(s16);
	const std::string res = a1.convert<std::string>();
	const std::string expected("[ \"\\\"quoted string\\\"\", 23 ]");
	assertTrue (res == expected);
}


void VarJSONTest::testStructToString()
{
	DynamicStruct aStruct;
	aStruct["First Name"] = "Junior";
	aStruct["Last Name"] = "POCO";
	aStruct["Age"] = 1;
	const Var a1(aStruct);
	const std::string res = a1.convert<std::string>();
	const std::string expected = "{ \"Age\": 1, \"First Name\": \"Junior\", \"Last Name\": \"POCO\" }";
	assertTrue (res == expected);
	assertTrue (aStruct.toString() == res);
}


void VarJSONTest::testOrderedStructToString()
{
	OrderedDynamicStruct aStruct;
	aStruct["First Name"] = "Junior";
	aStruct["Last Name"] = "POCO";
	aStruct["Age"] = 1;
	const Var a1(aStruct);
	const std::string res = a1.convert<std::string>();
	const std::string expected = "{ \"First Name\": \"Junior\", \"Last Name\": \"POCO\", \"Age\": 1 }";
	assertTrue(res == expected);
	assertTrue(aStruct.toString() == res);
}


void VarJSONTest::testStructToStringEscape()
{
	DynamicStruct aStruct;
	aStruct["Value"] = "Value with \" and \n";
	const Var a1(aStruct);
	const std::string res = a1.convert<std::string>();
	const std::string expected = "{ \"Value\": \"Value with \\\" and \\n\" }";
	assertTrue (res == expected);
	assertTrue (aStruct.toString() == res);
}


void VarJSONTest::testArrayOfStructsToString()
{
	std::vector<Var> s16;
	DynamicStruct aStruct;
	aStruct["First Name"] = "Junior";
	aStruct["Last Name"] = "POCO";
	aStruct["Age"] = 1;
	s16.push_back(aStruct);
	aStruct["First Name"] = "Senior";
	aStruct["Last Name"] = "POCO";
	aStruct["Age"] = 100;
	s16.push_back(aStruct);
	std::vector<Var> s16Cpy = s16;
	// recursive arrays!
	s16Cpy.push_back(s16);
	s16.push_back(s16Cpy);
	const Var a1(s16);
	const std::string res = a1.convert<std::string>();
	const std::string expected = "[ "
						"{ \"Age\": 1, \"First Name\": \"Junior\", \"Last Name\": \"POCO\" }, "
						"{ \"Age\": 100, \"First Name\": \"Senior\", \"Last Name\": \"POCO\" }, "
							"[ "
							"{ \"Age\": 1, \"First Name\": \"Junior\", \"Last Name\": \"POCO\" }, "
							"{ \"Age\": 100, \"First Name\": \"Senior\", \"Last Name\": \"POCO\" }, "
								"[ "
								"{ \"Age\": 1, \"First Name\": \"Junior\", \"Last Name\": \"POCO\" }, "
								"{ \"Age\": 100, \"First Name\": \"Senior\", \"Last Name\": \"POCO\" } "
								"] ] ]";

	assertTrue (res == expected);
	assertTrue (a1.toString() == res);
}


void VarJSONTest::testStructWithArraysToString()
{
	const std::string s1("string");
	constexpr Poco::Int8 s2(23);
	std::vector<Var> s16;
	s16.push_back(s1);
	s16.push_back(s2);
	const Var a1(s16);
	DynamicStruct addr;
	addr["Number"] = 4;
	addr["Street"] = "Unknown";
	addr["Country"] = "Carinthia";
	DynamicStruct aStruct;
	aStruct["First Name"] = "Junior";
	aStruct["Last Name"] = a1;
	aStruct["Age"] = 1;
	aStruct["Address"] = addr;
	const Var a2(aStruct);
	const std::string res = a2.convert<std::string>();
	const std::string expected = "{ \"Address\": { \"Country\": \"Carinthia\", \"Number\": 4, \"Street\": \"Unknown\" }, "
								"\"Age\": 1, \"First Name\": \"Junior\", \"Last Name\": [ \"string\", 23 ] }";

	assertTrue (res == expected);
	assertTrue (aStruct.toString() == res);
}


void VarJSONTest::testJSONDeserializeString()
{
	Var a("test");
	std::string tst = Var::toString(a);
	const Var b = Var::parse(tst);
	assertTrue (b.convert<std::string>() == "test");

	const Var c('c');
	tst = Var::toString(c);
	const Var b2 = Var::parse(tst);
	const char cc = b2.convert<char>();
	assertTrue (cc == 'c');

	tst = "{ \"a\": \"1\", \"b\": \"2\" \n}";
	a = Var::parse(tst);
	assertTrue (a.toString() == "{ \"a\": \"1\", \"b\": \"2\" }");

	tst = "{ \"a\": \"1\", \"b\": \"2\"\n}";
	a = Var::parse(tst);
	assertTrue (a.toString() == "{ \"a\": \"1\", \"b\": \"2\" }");

	tst = "{ \"message\": \"escape\\b\\f\\n\\r\\t\", \"path\": \"\\/dev\\/null\", \"zero\": null }";
	a = Var::parse(tst);
	assertTrue(a.toString() == "{ \"message\": \"escape\\b\\f\\n\\r\\t\", \"path\": \"/dev/null\", \"zero\": null }");
}


void VarJSONTest::testJSONDeserializePrimitives()
{
	constexpr Poco::Int8 i8(-12);
	constexpr Poco::UInt16 u16(2345);
	constexpr Poco::Int32 i32(-24343);
	Poco::UInt64 u64(1234567890);
	u64 *= u64;
	constexpr bool b = false;
	constexpr float f = 3.1415f;
	constexpr double d = 3.1415;

	const std::string s8 = Var::toString(i8);
	const std::string s16 = Var::toString(u16);
	const std::string s32 = Var::toString(i32);
	const std::string s64 = Var::toString(u64);
	const std::string sb = Var::toString(b);
	const std::string sf = Var::toString(f);
	const std::string sd = Var::toString(d);
	const Var a8 = Var::parse(s8);
	const Var a16 = Var::parse(s16);
	const Var a32 = Var::parse(s32);
	const Var a64 = Var::parse(s64);
	const Var ab = Var::parse(sb);
	const Var af = Var::parse(sf);
	const Var ad = Var::parse(sd);
	assertTrue (a8 == i8);
	assertTrue (a16 == u16);
	assertTrue (a32 == i32);
	assertTrue (a64 == u64);
	assertTrue (ab == b);
	assertTrue (af.convert<float>() == f);
	assertTrue (ad == d);
}


void VarJSONTest::testJSONDeserializeArray()
{
	constexpr Poco::Int8 i8(-12);
	constexpr Poco::UInt16 u16(2345);
	constexpr Poco::Int32 i32(-24343);
	Poco::UInt64 u64(1234567890);
	u64 *= u64;
	constexpr bool b = false;
	constexpr float f = 3.1415f;
	constexpr double d = 3.1415;
	const std::string s("test string");
	constexpr char c('x');
	std::vector<Var> aVec;
	aVec.push_back(i8);
	aVec.push_back(u16);
	aVec.push_back(i32);
	aVec.push_back(u64);
	aVec.push_back(b);
	aVec.push_back(f);
	aVec.push_back(d);
	aVec.push_back(s);
	aVec.push_back(c);

	const std::string sVec = Var::toString(aVec);
	Var a = Var::parse(sVec);
	assertTrue (a[0] == i8);
	assertTrue (a[1] == u16);
	assertTrue (a[2] == i32);
	assertTrue (a[3] == u64);
	assertTrue (a[4] == b);
	assertTrue (a[5].convert<float>() == f);
	assertTrue (a[6] == d);
	assertTrue (a[7] == s);
	assertTrue (a[8].convert<char>() == c);
}


void VarJSONTest::testJSONDeserializeComplex()
{
	constexpr Poco::Int8 i8(-12);
	constexpr Poco::UInt16 u16(2345);
	constexpr Poco::Int32 i32(-24343);
	Poco::UInt64 u64(1234567890);
	u64 *= u64;
	constexpr bool b = false;
	constexpr float f = 3.1415f;
	constexpr double d = 3.1415;
	const std::string s("test string");
	constexpr char c('x');
	DynamicStruct aStr;
	aStr["i8"] = i8;
	aStr["u16"] = u16;
	aStr["i32"] = i32;
	aStr["u64"] = u64;
	aStr["b"] = b;
	aStr["f"] = f;
	aStr["d"] = d;
	aStr["s"] = s;
	aStr["c"] = c;
	std::vector<Var> aVec;
	aVec.push_back(i8);
	aVec.push_back(u16);
	aVec.push_back(i32);
	aVec.push_back(u64);
	aVec.push_back(b);
	aVec.push_back(f);
	aVec.push_back(d);
	aVec.push_back(s);
	aVec.push_back(c);
	aVec.push_back(aStr);
	aStr["vec"] = aVec;

	const std::string sStr = Var::toString(aStr);
	Var a = Var::parse(sStr);
	assertTrue (a.isStruct());
	assertTrue (aStr["i8"] == i8);
	assertTrue (aStr["u16"] == u16);
	assertTrue (aStr["i32"] == i32);
	assertTrue (aStr["u64"] == u64);
	assertTrue (aStr["b"] == b);
	assertTrue (aStr["f"] == f);
	assertTrue (aStr["d"] == d);
	assertTrue (aStr["s"] == s);
	assertTrue (aStr["c"] == c);
	Var vecRet = a["vec"];
	assertTrue (vecRet.isArray());
	assertTrue (vecRet[0] == i8);
	assertTrue (vecRet[1] == u16);
	assertTrue (vecRet[2] == i32);
	assertTrue (vecRet[3] == u64);
	assertTrue (vecRet[4] == b);
	assertTrue (vecRet[5].convert<float>() == f);
	assertTrue (vecRet[6] == d);
	assertTrue (vecRet[7] == s);
	assertTrue (vecRet[8].convert<char>() == c);
	const Var strRet = vecRet[9];
	assertTrue (strRet.isStruct());
}


void VarJSONTest::testJSONDeserializeStruct()
{
	constexpr Poco::Int8 i8(-12);
	constexpr Poco::UInt16 u16(2345);
	constexpr Poco::Int32 i32(-24343);
	Poco::UInt64 u64(1234567890);
	u64 *= u64;
	constexpr bool b = false;
	constexpr float f = 3.1415f;
	constexpr double d = 3.1415;
	const std::string s("test string");
	constexpr char c('x');
	DynamicStruct aStr;
	aStr["i8"] = i8;
	aStr["u16"] = u16;
	aStr["i32"] = i32;
	aStr["u64"] = u64;
	aStr["b"] = b;
	aStr["f"] = f;
	aStr["d"] = d;
	aStr["s"] = s;
	aStr["c"] = c;

	const std::string sStr = Var::toString(aStr);
	Var a = Var::parse(sStr);
	assertTrue (a["i8"] == i8);
	assertTrue (a["u16"] == u16);
	assertTrue (a["i32"] == i32);
	assertTrue (a["u64"] == u64);
	assertTrue (a["b"] == b);
	assertTrue (a["f"].convert<float>() == f);
	assertTrue (a["d"] == d);
	assertTrue (a["s"] == s);
	assertTrue (a["c"].convert<char>() == c);
}


void VarJSONTest::testJSONRoundtripStruct()
{
	constexpr Poco::Int64 i64(-1234567890);
	Poco::UInt64 u64(1234567890);
	u64 *= u64;
	constexpr bool b = false;
	constexpr double d = 3.1415;
	const std::string s("test string");
	DynamicStruct aStr;
	aStr["i64"] = i64;
	aStr["u64"] = u64;
	aStr["b"] = b;
	aStr["d"] = d;
	aStr["s"] = s;

	const std::string sStr = Var::toString(aStr);
	Var a = Var::parse(sStr);
	assertTrue (a["i64"].isInteger());
	assertTrue (a["u64"].type() == typeid(Poco::Int64));
	assertTrue (a["b"].isBoolean());
	assertTrue (a["d"].isNumeric());
	assertTrue (a["s"].isString());

	const std::string serialized = Var::toString(a);
	assertTrue (sStr == serialized);
}


void VarJSONTest::testJSONDeserializeArrayWrongClose()
{
	// A parser that does not advance on '}' never returns; the worker thread bounds the test
	// and may outlive it, so the flag is shared instead of living on the stack.
	const std::string inputs[] = { "[}", "[a}" };
	for (const auto& json: inputs)
	{
		auto pThrown = std::make_shared<std::atomic<bool>>(false);
		Thread thread;
		thread.startFunc([json, pThrown]()
		{
			try
			{
				const Var v = Var::parse(json);
			}
			catch (DataFormatException&)
			{
				*pThrown = true;
			}
		});
		if (!thread.tryJoin(5000))
			failmsg("Var::parse did not return for " + json);
		assertTrue (*pThrown);
	}
}


void VarJSONTest::testJSONDeserializeMalformed()
{
	const std::string inputs[] = { "[1 2]", "{\"a\":1 \"b\":2}", "[", "[1", "{", "{\"a\":1" };
	for (const auto& json: inputs)
	{
		try
		{
			const Var v = Var::parse(json);
			failmsg("malformed JSON - must throw: " + json);
		}
		catch (DataFormatException&)
		{
		}
	}
}


void VarJSONTest::testJSONDeserializeNestingLimit()
{
	const std::string arrays128 = std::string(128, '[') + std::string(128, ']');
	const Var a = Var::parse(arrays128);
	assertTrue (a.isArray());

	std::string objects128;
	for (int i = 0; i < 128; ++i)
		objects128 += "{\"a\":";
	objects128 += "1" + std::string(128, '}');
	const Var s = Var::parse(objects128);
	assertTrue (s.isStruct());

	const std::string arrays129 = std::string(129, '[') + std::string(129, ']');
	try
	{
		const Var v = Var::parse(arrays129);
		failmsg("nesting deeper than 128 levels - must throw");
	}
	catch (DataFormatException&)
	{
	}

	const std::string objects129 = "{\"a\":" + objects128 + "}";
	try
	{
		const Var v = Var::parse(objects129);
		failmsg("nesting deeper than 128 levels - must throw");
	}
	catch (DataFormatException&)
	{
	}
}


void VarJSONTest::testJSONParseDecodesUnicodeEscapes()
{
	assertEqual ("Jos\xC3\xA9", Var::parse("\"Jos\\u00e9\"").extract<std::string>());
	assertEqual ("\xE2\x82\xAC", Var::parse("[\"\\u20AC\"]")[0].extract<std::string>());
	// U+1F600 as a surrogate pair
	assertEqual ("\xF0\x9F\x98\x80", Var::parse("\"\\ud83d\\uDE00\"").extract<std::string>());
	assertEqual (std::string(1, '\0'), Var::parse("\"\\u0000\"").extract<std::string>());
	assertEqual ("\"\\/\b\f\n\r\t", Var::parse("\"\\\"\\\\\\/\\b\\f\\n\\r\\t\"").extract<std::string>());

	const std::string invalid[] = { "\"\\ud83d\"", "\"\\ud83dx\"", "\"\\ud83d\\u0041\"", "\"\\ude00\"",
		"\"\\u12\"", "\"\\u12g4\"", "\"\\u+123\"", "\"\\x41\"", "\"\\a\"", "\"\\" };
	for (const std::string& json: invalid)
	{
		if (!throws<DataFormatException>([&json] { return Var::parse(json); }))
			failmsg("invalid escape sequence - must throw: " + json);
	}
}


void VarJSONTest::testJSONParseRejectsMalformedText()
{
	const std::string inputs[] = { "", " ", "[1,,2]", "{\"a\":}", "[1] x", "[1,]", "{\"a\":1,}", "-",
		"1e", "1e+", "--1", "abc", "'a'", "tru", "nulls", "{1:2}", "{\"a\" 1}", "[1 2]",
		"\"a", "\"a\x01\"", "[\"a\tb\"]", "\v1", "1\f", "[", "{" };
	for (const std::string& json: inputs)
	{
		if (!throws<DataFormatException>([&json] { return Var::parse(json); }))
			failmsg("malformed JSON - must throw: " + json);
	}

	const Var value = Var::parse(" \t\r\n[ 1 , {\"a\" : true } ]\n");
	assertEqual (2, value.size());
	assertTrue (value[1]["a"] == true);
}


void VarJSONTest::testJSONParseNumbers()
{
	const Var exponent = Var::parse("1e3");
	assertTrue (exponent.type() == typeid(double));
	assertTrue (exponent == 1000.0);
	assertTrue (Var::parse("-2.5E-1") == -0.25);
	assertTrue (Var::parse("1E+2") == 100.0);
	assertTrue (Var::parse("0.5").type() == typeid(double));

	assertTrue (Var::parse("3").type() == typeid(Poco::Int64));
	assertTrue (Var::parse("-0").type() == typeid(Poco::Int64));
	const Var maxSigned = Var::parse("9223372036854775807");
	assertTrue (maxSigned.type() == typeid(Poco::Int64));
	assertTrue (maxSigned == std::numeric_limits<Poco::Int64>::max());
	const Var minSigned = Var::parse("-9223372036854775808");
	assertTrue (minSigned.type() == typeid(Poco::Int64));
	assertTrue (minSigned == std::numeric_limits<Poco::Int64>::min());
	const Var aboveSigned = Var::parse("9223372036854775808");
	assertTrue (aboveSigned.type() == typeid(Poco::UInt64));
	assertTrue (aboveSigned == static_cast<Poco::UInt64>(9223372036854775808ULL));
	const std::string outOfRange[] = { "18446744073709551616", "-9223372036854775809", "[100000000000000000000000]",
		"1e400", "-1e400", "1.8e308", "{\"a\":-2E+999}" };
	for (const std::string& json: outOfRange)
	{
		if (!throws<DataFormatException>([&json] { return Var::parse(json); }))
			failmsg("number out of range - must throw DataFormatException: " + json);
	}
	const Var underflow = Var::parse("1e-400");
	assertTrue (underflow.type() == typeid(double));
	assertTrue (underflow == 0.0);
}


void VarJSONTest::testParseNumberForms()
{
	// A sign, leading zeros and a decimal point without digits on one side are accepted.
	const std::vector<std::pair<std::string, Poco::Int64>> integers{ {"03", 3}, {"+5", 5}, {"-03", -3}, {"007", 7},
		{"00", 0}, {"-0", 0} };
	for (const auto& [json, expected]: integers)
	{
		const Var value = Var::parse(json);
		if (value.type() != typeid(Poco::Int64) || value.extract<Poco::Int64>() != expected)
			failmsg("not the Int64 " + std::to_string(expected) + ": " + json);
	}
	const std::vector<std::pair<std::string, double>> doubles{ {".5", 0.5}, {"5.", 5.0}, {"+.5", 0.5}, {"-.5", -0.5},
		{"1.e3", 1000.0}, {".5e1", 5.0}, {"01.50", 1.5}, {"1e3", 1000.0} };
	for (const auto& [json, expected]: doubles)
	{
		const Var value = Var::parse(json);
		if (value.type() != typeid(double) || value.extract<double>() != expected)
			failmsg("not the double " + std::to_string(expected) + ": " + json);
	}
	const Var maxUnsigned = Var::parse("18446744073709551615");
	assertTrue (maxUnsigned.type() == typeid(Poco::UInt64));
	assertTrue (maxUnsigned.extract<Poco::UInt64>() == std::numeric_limits<Poco::UInt64>::max());

	const Var array = Var::parse("[01, +2, .5]");
	assertEqual (3, array.size());
	assertTrue (array[0].type() == typeid(Poco::Int64));
	assertTrue (array[0].extract<Poco::Int64>() == 1);
	assertTrue (array[1].type() == typeid(Poco::Int64));
	assertTrue (array[1].extract<Poco::Int64>() == 2);
	assertTrue (array[2].type() == typeid(double));
	assertTrue (array[2].extract<double>() == 0.5);

	const std::string invalid[] = { "+", "-", ".", "+.", "-.", "e5", ".e5", "1e", "1e+", "--1", "+-1", "0x10",
		"1.2.3", "1,5", "NaN", "Infinity", "nan", "inf" };
	for (const std::string& json: invalid)
	{
		if (!throws<DataFormatException>([&json] { return Var::parse(json); }))
			failmsg("not a number - must throw: " + json);
	}
}


void VarJSONTest::testJSONParseQuotesPartOfLongNumber()
{
	const auto messageOf = [](const std::string& json) -> std::string
	{
		try
		{
			static_cast<void>(Var::parse(json));
		}
		catch (DataFormatException& exc)
		{
			// Without the stack trace that a build with ENABLE_TRACE appends.
			return exc.message().substr(0, exc.message().find('\n'));
		}
		return "no DataFormatException";
	};

	const std::string digits(10000, '1');
	const std::string quoted = std::string(40, '1') + "...";
	assertEqual ("JSON number " + quoted + " at position 0 is outside the range of Int64 and UInt64", messageOf(digits));
	assertEqual ("JSON number " + quoted + " at position 1 is outside the range of double", messageOf("[" + digits + ".5]"));
	assertEqual ("JSON number 99999999999999999999 at position 0 is outside the range of Int64 and UInt64",
		messageOf("99999999999999999999"));
}


void VarJSONTest::testContainerToStringAssigns()
{
	std::string text("x");
	Var(std::vector<Var>{1, 2}).convert(text);
	assertEqual ("[ 1, 2 ]", text);
	text = "x";
	Var(std::list<Var>{1, 2}).convert(text);
	assertEqual ("[ 1, 2 ]", text);
	text = "x";
	Var(std::deque<Var>{1, 2}).convert(text);
	assertEqual ("[ 1, 2 ]", text);
	text = "x";
	Var(Pair<std::string>("k", 1)).convert(text);
	assertEqual ("{ \"k\": 1 }", text);
}


void VarJSONTest::testJSONOutputOfUTF16String()
{
	const auto text = UnicodeConverter::to<UTF16String>("Jos\xC3\xA9 \"q\"");
	const std::string expected("\"Jos\xC3\xA9 \\\"q\\\"\"");
	assertEqual (expected, Var::toString(Var(text)));
	DynamicStruct object;
	object["name"] = text;
	assertEqual ("{ \"name\": " + expected + " }", Var::toString(object));
	assertEqual ("{ \"name\": " + expected + " }", Var(object).convert<std::string>());
	assertEqual ("[ " + expected + " ]", Var::toString(std::vector<Var>{Var(text)}));
	assertEqual ("\"\"", Var::toString(Var(UTF16String())));
}


void VarJSONTest::testJSONOutputOfNonFiniteNumbers()
{
	const double inf = std::numeric_limits<double>::infinity();
	const double nan = std::numeric_limits<double>::quiet_NaN();
	assertEqual ("null", Var::toString(Var(nan)));
	assertEqual ("null", Var::toString(Var(inf)));
	assertEqual ("null", Var::toString(Var(-inf)));
	assertEqual ("null", Var::toString(Var(std::numeric_limits<float>::infinity())));
	assertEqual ("null", Var::toString(Var(std::numeric_limits<long double>::quiet_NaN())));
	assertEqual ("[ 1.5, null, null ]", Var::toString(std::vector<Var>{Var(1.5), Var(nan), Var(inf)}));
	DynamicStruct object;
	object["x"] = nan;
	assertEqual ("{ \"x\": null }", Var(object).convert<std::string>());
}


void VarJSONTest::testJSONRoundTripOfNestedValues()
{
	DynamicStruct inner;
	inner["text"] = "quote \" backslash \\ slash / control \x01\x1f tab \t newline \n";
	inner["unicode"] = "Jos\xC3\xA9 \xF0\x9F\x98\x80";
	inner["empty"] = "";
	inner["null"] = Var();
	inner["true"] = true;
	inner["false"] = false;
	inner["integer"] = -42;
	inner["large"] = std::numeric_limits<Poco::UInt64>::max();
	inner["fraction"] = 0.1;
	inner["tiny"] = 5e-324;
	inner["huge"] = 1.7976931348623157e308;
	DynamicStruct outer;
	outer["object"] = inner;
	outer["array"] = std::vector<Var>{Var(inner), Var(std::vector<Var>()), Var(DynamicStruct()), Var(1), Var("x")};
	const Var value(outer);

	const std::string json = Var::toString(value);
	const Var parsed = Var::parse(json);
	assertTrue (parsed == value);
	assertEqual (json, Var::toString(parsed));
	for (const auto& [name, member]: inner)
	{
		assertTrue (parsed["object"][name] == member);
		assertTrue (parsed["array"][0][name] == member);
	}
}


void VarJSONTest::testAppendJSON()
{
	std::string json("[");
	Var(1).appendJSON(json);
	json.append(", ");
	Var().appendJSON(json);
	json.append(", ");
	Var("a\"b").appendJSON(json);
	json.append(", ");
	Pair<std::string>("k", 2).appendJSON(json);
	json.append("]");
	assertEqual ("[1, null, \"a\\\"b\", { \"k\": 2 }]", json);
}


void VarJSONTest::testJSONOutputOfChar()
{
	assertEqual ("\"a\"", Var::toString(Var('a')));
	assertEqual ("\"\\\"\"", Var::toString(Var('"')));
	assertEqual ("\"\x7F\"", Var::toString(Var('\x7F')));
	assertEqual ("\"\xC2\x80\"", Var::toString(Var(static_cast<char>(0x80))));
	assertEqual ("\"\xC3\xA4\"", Var::toString(Var(static_cast<char>(0xE4))));
	assertEqual ("\"\xC3\xBF\"", Var::toString(Var(static_cast<char>(0xFF))));

	std::string json;
	Poco::Dynamic::Impl::appendJSONString(json, Var(static_cast<char>(0xE4)));
	assertEqual ("\"\xC3\xA4\"", json);

	// The conversion to a string still gives the byte.
	assertEqual ("\xE4", Var(static_cast<char>(0xE4)).convert<std::string>());
}


void VarJSONTest::testJSONOutputOfNegativeZero()
{
	assertEqual ("0", Var::toString(Var(-0.0)));
	assertEqual ("0", Var::toString(Var(-0.0f)));
	assertEqual ("0", Var::toString(Var(-0.0L)));
	assertEqual ("0", Var::toString(Var(0.0)));

	const std::string json = Var::toString(Var::parse("[-0.0,-0e5,-1e-400,0.0]"));
	assertEqual ("[ 0, 0, 0, 0 ]", json);
	assertEqual (json, Var::toString(Var::parse(json)));
}


void VarJSONTest::setUp()
{
}


void VarJSONTest::tearDown()
{
}


CppUnit::Test* VarJSONTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("VarJSONTest");

	CppUnit_addTest(pSuite, VarJSONTest, testArrayToString);
	CppUnit_addTest(pSuite, VarJSONTest, testArrayToStringEscape);
	CppUnit_addTest(pSuite, VarJSONTest, testStructToString);
	CppUnit_addTest(pSuite, VarJSONTest, testOrderedStructToString);
	CppUnit_addTest(pSuite, VarJSONTest, testStructToStringEscape);
	CppUnit_addTest(pSuite, VarJSONTest, testArrayOfStructsToString);
	CppUnit_addTest(pSuite, VarJSONTest, testStructWithArraysToString);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeString);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializePrimitives);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeArray);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeStruct);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeComplex);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONRoundtripStruct);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeArrayWrongClose);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeMalformed);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONDeserializeNestingLimit);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONParseDecodesUnicodeEscapes);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONParseRejectsMalformedText);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONParseNumbers);
	CppUnit_addTest(pSuite, VarJSONTest, testParseNumberForms);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONParseQuotesPartOfLongNumber);
	CppUnit_addTest(pSuite, VarJSONTest, testContainerToStringAssigns);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONOutputOfUTF16String);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONOutputOfNonFiniteNumbers);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONRoundTripOfNestedValues);
	CppUnit_addTest(pSuite, VarJSONTest, testAppendJSON);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONOutputOfChar);
	CppUnit_addTest(pSuite, VarJSONTest, testJSONOutputOfNegativeZero);

	return pSuite;
}
