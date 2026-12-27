//
// UTF8StringTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "UTF8StringTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/UTF8String.h"
#include "Poco/Unicode.h"
#include <limits>


using Poco::UTF8;
using Poco::Unicode;


template <typename... Args>
concept IsAcceptedByUTF8ICompare = requires(const Args&... args) { UTF8::icompare(args...); };


UTF8StringTest::UTF8StringTest(const std::string& name): CppUnit::TestCase(name)
{
}


UTF8StringTest::~UTF8StringTest() = default;


void UTF8StringTest::testCompare()
{
	std::string a1("aaaaa");
	std::string b1("bbbbb");

	assertTrue (UTF8::icompare(a1, b1) < 0);

	std::string a2("aaaaa");
	std::string b2("BBBBB");

	assertTrue (UTF8::icompare(a2, b2) < 0);

	std::string a3("AAAAA");
	std::string b3("bbbbb");

	assertTrue (UTF8::icompare(a3, b3) < 0);

	std::string a4("aaaaa");
	std::string b4("AAAAA");

	assertTrue (UTF8::icompare(a4, b4) == 0);

	std::string a5("AAAAA");
	std::string b5("bbbbb");

	assertTrue (UTF8::icompare(a5, b5) < 0);

	std::string a6("\303\274\303\266\303\244"); // "u"o"a
	std::string b6("\303\234\303\226\303\204"); // "U"O"A

	assertTrue (UTF8::icompare(a6, b6) == 0);

	const std::string a7("xxAAAzz");
	const std::string b7("YaaaX");
	const std::string c7("YaaaZ");
	assertTrue (UTF8::icompare(a7, 2, std::string::npos, "aaazz") == 0);
	assertTrue (UTF8::icompare(b7, 1, 4, b7, 1, std::string::npos) == 0);
	assertTrue (UTF8::icompare(a7, 2, std::string::npos, c7, 1) == 0);

	static_assert(IsAcceptedByUTF8ICompare<std::string, std::string::size_type, std::string::size_type, const char*>);
	static_assert(!IsAcceptedByUTF8ICompare<std::string, std::string::size_type, const char*>);
}


void UTF8StringTest::testTransform()
{
	std::string s1("abcde");
	UTF8::toUpperInPlace(s1);
	assertTrue (s1 == "ABCDE");

	std::string s2("aBcDe123");
	UTF8::toUpperInPlace(s2);
	assertTrue (s2 == "ABCDE123");

	std::string s3("\303\274\303\266\303\244"); // "u"o"a
	UTF8::toUpperInPlace(s3);
	assertTrue (s3 == "\303\234\303\226\303\204"); // "U"O"A
	UTF8::toLowerInPlace(s3);
	assertTrue (s3 == "\303\274\303\266\303\244"); // "u"o"a

	// a mix of invalid sequences
	std::string str = "\xC2\xE5\xF0\xF8\xE8\xED\xFB+-++";
	assertTrue ("???????+-++" == UTF8::toLower(str));
}


void UTF8StringTest::testCaseVariants()
{
	struct CaseMapping
	{
		int ch;
		int upper;
		int lower;
	};

	// letters with more than two case variants
	static constexpr CaseMapping MAPPINGS[] =
	{
		{0x00B5, 0x039C, 0x00B5}, // micro sign
		{0x039C, 0x039C, 0x03BC}, // Greek mu
		{0x03BC, 0x039C, 0x03BC},
		{0x0399, 0x0399, 0x03B9}, // Greek iota
		{0x03B9, 0x0399, 0x03B9},
		{0x03A3, 0x03A3, 0x03C3}, // Greek sigma
		{0x03C3, 0x03A3, 0x03C3},
		{0x03C2, 0x03A3, 0x03C2}, // Greek final sigma
		{0x0432, 0x0412, 0x0432}, // Cyrillic ve
		{0x1C80, 0x0412, 0x1C80}, // Cyrillic rounded ve
		{0x01C4, 0x01C4, 0x01C6}, // DZ with caron
		{0x01C5, 0x01C4, 0x01C6}, // title case
		{0x01C6, 0x01C4, 0x01C6}
	};

	for (const auto& mapping: MAPPINGS)
	{
		assertEqual (mapping.upper, Unicode::toUpper(mapping.ch));
		assertEqual (mapping.lower, Unicode::toLower(mapping.ch));
	}

	assertEqual (0x1F88, Unicode::toUpper(0x1F80)); // has a title case letter only
	assertEqual (0x10FFFF, Unicode::toUpper(0x10FFFF));
	assertEqual (0x110000, Unicode::toLower(0x110000));

	// "mikros" with a final sigma
	assertTrue (UTF8::toUpper("\xCE\xBC\xCE\xB9\xCE\xBA\xCF\x81\xCE\xBF\xCF\x82") == "\xCE\x9C\xCE\x99\xCE\x9A\xCE\xA1\xCE\x9F\xCE\xA3");
}


void UTF8StringTest::testInvalidSequence()
{
	Unicode::CharacterProperties props;
	Unicode::properties(-1, props);
	assertTrue (props.category == Unicode::UCP_OTHER);
	assertTrue (props.type == Unicode::UCP_CONTROL);

	const int minInt = std::numeric_limits<int>::min();
	Unicode::properties(minInt, props);
	assertTrue (props.category == Unicode::UCP_OTHER);
	assertTrue (props.type == Unicode::UCP_CONTROL);

	assertTrue (!Unicode::isUpper(-1));
	assertTrue (!Unicode::isLower(-1));
	assertTrue (Unicode::toLower(-1) == -1);
	assertTrue (Unicode::toUpper(minInt) == minInt);

	// TextIterator yields -1 for the invalid byte 0xFF.
	assertTrue (UTF8::icompare(std::string("a\xFF"), std::string("A\xFF")) == 0);

	// The character after a truncated sequence is compared.
	assertTrue (UTF8::icompare(std::string("\xC3" "a"), std::string("\xC3" "b")) < 0);
	assertTrue (UTF8::icompare(std::string("\xC3" "a"), std::string("\xC3" "A")) == 0);
}


void UTF8StringTest::testEscape()
{
	std::string s1("A \t, a \v, and an \a walk into a |, and the barman says \xD0\x82");

	assertTrue (UTF8::escape(s1) == "A \\t, a \\v, and an \\a walk into a |, and the barman says \\u0402");
	assertTrue (UTF8::escape(s1, true) == "A \\t, a \\u000B, and an \\u0007 walk into a |, and the barman says \\u0402");
}


void UTF8StringTest::testUnescape()
{
	std::string s1("A \\t, a \\u000B, and an \\u0007 walk into a |, and the barman says \\u0402");
	std::string s2("A \\t, a \\v, and an \\a walk into a |, and the barman says \\u0402");
	std::string s3("\\\\");

	assertTrue (UTF8::unescape(s1) == "A \t, a \v, and an \a walk into a |, and the barman says \xD0\x82");
	assertTrue (UTF8::unescape(s2) == "A \t, a \v, and an \a walk into a |, and the barman says \xD0\x82");
	assertTrue (UTF8::unescape(s3) == "\\");
}


void UTF8StringTest::testUnescapeTrailingBackslash()
{
	assertTrue (UTF8::unescape("ab\\") == "ab\\");

	// The range ends after the backslash; the characters that follow must not be read.
	const std::string s("ab\\nXYZ");
	assertTrue (UTF8::unescape(s.begin(), s.begin() + 3) == "ab\\");
}


void UTF8StringTest::testNormalize()
{
	const std::string INPUT("\303\274\303\266\303\244"); // "u"o"a
	const std::string NFD("\165\314\210\157\314\210\141\314\210");

	std::string nfd = UTF8::normalize(INPUT, UTF8::NORMALIZATION_FORM_D);
	assertTrue (nfd == NFD);

	nfd = UTF8::normalize(INPUT.begin(), INPUT.end(), UTF8::NORMALIZATION_FORM_D);
	assertTrue (nfd == NFD);

	std::string nfc = UTF8::normalize(nfd, UTF8::NORMALIZATION_FORM_C);
	assertTrue (nfc == INPUT);

	nfc = UTF8::normalize(nfd.begin(), nfd.end(), UTF8::NORMALIZATION_FORM_C);
	assertTrue (nfc == INPUT);
}


void UTF8StringTest::setUp()
{
}


void UTF8StringTest::tearDown()
{
}


CppUnit::Test* UTF8StringTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("UTF8StringTest");

	CppUnit_addTest(pSuite, UTF8StringTest, testCompare);
	CppUnit_addTest(pSuite, UTF8StringTest, testTransform);
	CppUnit_addTest(pSuite, UTF8StringTest, testCaseVariants);
	CppUnit_addTest(pSuite, UTF8StringTest, testInvalidSequence);
	CppUnit_addTest(pSuite, UTF8StringTest, testEscape);
	CppUnit_addTest(pSuite, UTF8StringTest, testUnescape);
	CppUnit_addTest(pSuite, UTF8StringTest, testUnescapeTrailingBackslash);
	CppUnit_addTest(pSuite, UTF8StringTest, testNormalize);

	return pSuite;
}
