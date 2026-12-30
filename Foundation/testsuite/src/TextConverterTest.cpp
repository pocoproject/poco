//
// TextConverterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TextConverterTest.h"
#include "FaultyEncoding.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/TextConverter.h"
#include "Poco/Exception.h"
#include "Poco/ASCIIEncoding.h"
#include "Poco/Latin1Encoding.h"
#include "Poco/Latin2Encoding.h"
#include "Poco/Latin9Encoding.h"
#include "Poco/Windows1250Encoding.h"
#include "Poco/Windows1251Encoding.h"
#include "Poco/Windows1252Encoding.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/Unicode.h"
#include <string_view>
#include <type_traits>


using namespace Poco;


static_assert(std::is_constructible_v<TextConverter, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<TextConverter, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<TextConverter, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<TextConverter, UTF8Encoding, ASCIIEncoding>,
	"TextConverter must not accept temporary encodings, as they would dangle");


TextConverterTest::TextConverterTest(const std::string& name): CppUnit::TestCase(name)
{
}


TextConverterTest::~TextConverterTest() = default;


void TextConverterTest::testIdentityASCII()
{
	ASCIIEncoding encoding;
	TextConverter converter(encoding, encoding);

	std::string empty;
	std::string result0;
	std::size_t errors = converter.convert(empty, result0);
	assertTrue (result0 == empty);
	assertTrue (errors == 0);

	std::string fooBar = "foo bar";
	std::string result1;
	errors = converter.convert(fooBar, result1);
	assertTrue (result1 == fooBar);
	assertTrue (errors == 0);

	std::string result2;
	errors = converter.convert(fooBar.data(), fooBar.length(), result2);
	assertTrue (result2 == fooBar);
	assertTrue (errors == 0);

	std::string result3;
	errors = converter.convert("", 0, result3);
	assertTrue (result3.empty());
	assertTrue (errors == 0);

	std::string x = "x";
	std::string result4;
	errors = converter.convert(x, result4);
	assertTrue (result4 == x);
	assertTrue (errors == 0);

	std::string result5;
	errors = converter.convert("x", 1, result5);
	assertTrue (result5 == x);
	assertTrue (errors == 0);
}


void TextConverterTest::testIdentityUTF8()
{
	UTF8Encoding encoding;
	TextConverter converter(encoding, encoding);

	std::string empty;
	std::string result0;
	std::size_t errors = converter.convert(empty, result0);
	assertTrue (result0 == empty);
	assertTrue (errors == 0);

	std::string fooBar = "foo bar";
	std::string result1;
	errors = converter.convert(fooBar, result1);
	assertTrue (result1 == fooBar);
	assertTrue (errors == 0);

	std::string result2;
	errors = converter.convert(fooBar.data(), fooBar.length(), result2);
	assertTrue (result2 == fooBar);
	assertTrue (errors == 0);

	std::string result3;
	errors = converter.convert("", 0, result3);
	assertTrue (result3.empty());
	assertTrue (errors == 0);

	const unsigned char greek[] = {0x20, 0xce, 0xba, 0xe1, 0xbd, 0xb9, 0xcf, 0x83, 0xce, 0xbc, 0xce, 0xb5, 0x20, 0x00};
	std::string text(reinterpret_cast<const char*>(greek));

	std::string result4;
	errors = converter.convert(text, result4);
	assertTrue (result4 == text);
	assertTrue (errors == 0);

	std::string result5;
	errors = converter.convert(reinterpret_cast<const char*>(greek), 13, result5);
	assertTrue (result5 == text);
	assertTrue (errors == 0);

	std::string x = "x";
	std::string result6;
	errors = converter.convert(x, result6);
	assertTrue (result6 == x);
	assertTrue (errors == 0);

	std::string result7;
	errors = converter.convert("x", 1, result7);
	assertTrue (result7 == x);
	assertTrue (errors == 0);

	std::string utfChar(reinterpret_cast<const char*>(greek) + 1, 2);
	std::string result8;
	errors = converter.convert(utfChar, result8);
	assertTrue (result8 == utfChar);
	assertTrue (errors == 0);

	std::string result9;
	errors = converter.convert(reinterpret_cast<const char*>(greek) + 1, 2, result9);
	assertTrue (result9 == utfChar);
	assertTrue (errors == 0);
}


void TextConverterTest::testUTF8toASCII()
{
	UTF8Encoding utf8Encoding;
	ASCIIEncoding asciiEncoding;
	TextConverter converter(utf8Encoding, asciiEncoding);

	const unsigned char greek[] = {0x20, 0xce, 0xba, 0xe1, 0xbd, 0xb9, 0xcf, 0x83, 0xce, 0xbc, 0xce, 0xb5, 0x20, 0x41, 0x42, 0x00};
	std::string text(reinterpret_cast<const char*>(greek));
	std::string result0;
	std::size_t errors = converter.convert(text, result0);
	assertTrue (result0 == " ????? AB");
	assertTrue (errors == 0);

	std::string result1;
	errors = converter.convert("abcde", 5, result1);
	assertTrue (result1 == "abcde");
}


void TextConverterTest::testLatin1toUTF8()
{
	Latin1Encoding latin1Encoding;
	UTF8Encoding utf8Encoding;
	TextConverter converter(latin1Encoding, utf8Encoding);

	const unsigned char latin1Chars[] = {'g', 252, 'n', 't', 'e', 'r', 0};
	const unsigned char utf8Chars[]   = {'g', 195, 188, 'n', 't', 'e', 'r', 0};
	std::string latin1Text(reinterpret_cast<const char*>(latin1Chars));
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));

	std::string result0;
	std::size_t errors = converter.convert(latin1Text, result0);
	assertTrue (result0 == utf8Text);
	assertTrue (errors == 0);
	assertEqual(static_cast<long>(result0.size()), 7);

	std::string result1;
	errors = converter.convert(latin1Chars, 6, result1);
	assertTrue (result1 == utf8Text);
	assertTrue (errors == 0);
}


void TextConverterTest::testLatin2toUTF8()
{
	Latin2Encoding latinEncoding;
	UTF8Encoding utf8Encoding;
	TextConverter converter(latinEncoding, utf8Encoding);

	const unsigned char latinChars[26] = { 	0xb5, 0xb9, 0xe8, 0xbb, 0xbe, 0xfd, 0xe1, 0xed, 0xe9, 0xfa, 0xe4, 0xf4,
									  0x20, 0xa5, 0xa9, 0xc8, 0xab, 0xae, 0xdd, 0xc1, 0xcd, 0xc9, 0xda, 0xc4, 0xd4, 0x00 };
	const unsigned char utf8Chars[] = "ľščťžýáíéúäô ĽŠČŤŽÝÁÍÉÚÄÔ";
	std::string latinText(reinterpret_cast<const char*>(latinChars));
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));

	std::string result0;
	std::size_t errors = converter.convert(latinText, result0);
	assertEqual (result0, utf8Text);
	assertEqual (errors, 0);
	assertEqual(static_cast<long>(result0.size()), 49);

	std::string result1;
	errors = converter.convert(latinChars, 25, result1);
	assertEqual (result1, utf8Text);
	assertEqual (errors, 0);
	assertEqual(static_cast<long>(result1.size()), 49);
}


void TextConverterTest::testLatin9toUTF8()
{
	Latin9Encoding latinEncoding;
	UTF8Encoding utf8Encoding;
	TextConverter converter(latinEncoding, utf8Encoding);

	const unsigned char latinChars[26] = { 	0x3f, 0xa8, 0x3f, 0x3f, 0xb8, 0xfd, 0xe1, 0xed, 0xe9, 0xfa, 0xe4, 0xf4,
									  0x20, 0x3f, 0xa6, 0x3f, 0x3f, 0xb4, 0xdd, 0xc1, 0xcd, 0xc9, 0xda, 0xc4, 0xd4, 0x00 };
	const unsigned char utf8Chars[] = "?š??žýáíéúäô ?Š??ŽÝÁÍÉÚÄÔ";
	std::string latinText(reinterpret_cast<const char*>(latinChars));
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));

	std::string result0;
	std::size_t errors = converter.convert(latinText, result0);
	assertEqual (result0, utf8Text);
	assertEqual (errors, 0);
	assertEqual(static_cast<long>(result0.size()), 43);

	std::string result1;
	errors = converter.convert(latinChars, 25, result1);
	assertEqual(result1, utf8Text);
	assertEqual(static_cast<long>(errors), 0);
	assertEqual(static_cast<long>(result1.size()), 43);
}


void TextConverterTest::testCP1250toUTF8()
{
	Windows1250Encoding latinEncoding;
	UTF8Encoding utf8Encoding;
	TextConverter converter(latinEncoding, utf8Encoding);

	const unsigned char latinChars[26] = { 	0xbe, 0x9a, 0xe8, 0x9d, 0x9e, 0xfd, 0xe1, 0xed, 0xe9, 0xfa, 0xe4, 0xf4,
									  0x20, 0xbc, 0x8a, 0xc8, 0x8d, 0x8e, 0xdd, 0xc1, 0xcd, 0xc9, 0xda, 0xc4, 0xd4, 0x00 };
	const unsigned char utf8Chars[] = "ľščťžýáíéúäô ĽŠČŤŽÝÁÍÉÚÄÔ";
	std::string latinText(reinterpret_cast<const char*>(latinChars));
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));

	std::string result0;
	std::size_t errors = converter.convert(latinText, result0);
	assertEqual (result0, utf8Text);
	assertEqual (errors, 0);
	assertEqual(static_cast<long>(result0.size()), 49);

	std::string result1;
	errors = converter.convert(latinChars, 25, result1);
	assertEqual(result1, utf8Text);
	assertEqual(static_cast<long>(errors), 0);
	assertEqual(static_cast<long>(result1.size()), 49);
}


void TextConverterTest::testCP1251toUTF8()
{
	Windows1251Encoding latinEncoding;
	UTF8Encoding utf8Encoding;
	TextConverter converter(latinEncoding, utf8Encoding);

	const unsigned char latinChars[32] = { 	0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff, 0x00 };
	const unsigned char utf8Chars[] = "бвгдежзийклмнопрстуфхцчшщъыьэюя";
	std::string latinText(reinterpret_cast<const char*>(latinChars));
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));

	std::string result0;
	std::size_t errors = converter.convert(latinText, result0);
	assertEqual (result0, utf8Text);
	assertEqual (errors, 0);
	assertEqual(static_cast<long>(result0.size()), 62);

	std::string result1;
	errors = converter.convert(latinChars, 31, result1);
	assertEqual (result1, utf8Text);
	assertEqual (errors, 0);
	assertEqual(static_cast<long>(result1.size()), 62);
}


void TextConverterTest::testCP1252toUTF8()
{
	Windows1252Encoding latinEncoding;
	UTF8Encoding utf8Encoding;
	TextConverter converter(latinEncoding, utf8Encoding);

	const unsigned char latinChars[26] = { 	0x3f, 0x9a, 0x3f, 0x3f, 0x9e, 0xfd, 0xe1, 0xed, 0xe9, 0xfa, 0xe4, 0xf4,
									  0x20, 0x3f, 0x8a, 0x3f, 0x3f, 0x8e, 0xdd, 0xc1, 0xcd, 0xc9, 0xda, 0xc4, 0xd4, 0x00 };
	const unsigned char utf8Chars[] = "?š??žýáíéúäô ?Š??ŽÝÁÍÉÚÄÔ";
	std::string latinText(reinterpret_cast<const char*>(latinChars));
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));

	std::string result0;
	std::size_t errors = converter.convert(latinText, result0);
	assertEqual(result0, utf8Text);
	assertEqual(errors, 0);
	assertEqual(static_cast<long>(result0.size()), 43);

	std::string result1;
	errors = converter.convert(latinChars, 25, result1);
	assertEqual(result1, utf8Text);
	assertEqual(errors, 0);
	assertEqual(static_cast<long>(result1.size()), 43);
}


void TextConverterTest::testFaultyEncoding()
{
	FaultyEncoding faultyEncoding(-2);
	ASCIIEncoding asciiEncoding;
	TextConverter converter(faultyEncoding, asciiEncoding);

	std::string result0;
	std::size_t errors = converter.convert("ab", 2, result0);
	assertEqual (result0, "?");
	assertEqual (errors, 1);

	std::string result1;
	errors = converter.convert("ab", result1);
	assertEqual (result1, "?");
	assertEqual (errors, 1);

	// Every sequence the encoding gives up on is an error of its own.
	std::string result2;
	errors = converter.convert("abcd", result2);
	assertEqual (result2, "??");
	assertEqual (errors, 2);

	// The encoding asks for more bytes than the longest sequence has.
	const FaultyEncoding longEncoding(-TextEncoding::MAX_SEQUENCE_LENGTH - 1);
	std::string result3;
	errors = TextConverter(longEncoding, asciiEncoding).convert("abcdefg", result3);
	assertEqual ("??", result3);
	assertEqual (2, errors);
}


void TextConverterTest::testInvalidBuffer()
{
	ASCIIEncoding encoding;
	TextConverter converter(encoding, encoding);
	const std::string unchanged = "unchanged";
	std::string result = unchanged;

	try
	{
		converter.convert(nullptr, 1, result);
		fail ("must fail");
	}
	catch (NullPointerException&)
	{
	}
	assertEqual (result, unchanged);
}


void TextConverterTest::testEmptyBuffer()
{
	ASCIIEncoding encoding;
	TextConverter converter(encoding, encoding);
	const std::string unchanged = "unchanged";
	std::string result = unchanged;

	std::size_t errors = converter.convert(nullptr, 0, result);
	assertEqual (result, unchanged);
	assertEqual (errors, 0);

	errors = converter.convert("x", 0, result);
	assertEqual (result, unchanged);
	assertEqual (errors, 0);
}


void TextConverterTest::testStringView()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;
	TextConverter converter(utf8Encoding, latin1Encoding);
	const std::string text = "abc\xc3\xa4" "def";

	std::string result0;
	std::size_t errors = converter.convert(std::string_view(text).substr(2, 3), result0);
	assertEqual (result0, "c\xe4");
	assertEqual (errors, 0);

	// The bytes after the view would complete the sequence that the view cuts off.
	std::string result1;
	errors = converter.convert(std::string_view(text).substr(2, 2), result1);
	assertEqual (result1, "c?");
	assertEqual (errors, 1);

	const std::string unchanged = "unchanged";
	std::string result2 = unchanged;
	errors = converter.convert(std::string_view(), result2);
	assertEqual (result2, unchanged);
	assertEqual (errors, 0);

	std::string result3;
	errors = converter.convert("abc", result3, Unicode::toUpper);
	assertEqual (result3, "ABC");
	assertEqual (errors, 0);

	// The source is the destination, whose storage the first append
	// reallocates.
	std::string result4(32, 'a');
	result4.append("\xc3\xa4");
	result4.shrink_to_fit();
	errors = converter.convert(result4, result4);
	assertEqual (result4, std::string(32, 'a') + "\xc3\xa4" + std::string(32, 'a') + "\xe4");
	assertEqual (errors, 0);
}


void TextConverterTest::testErrors()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;
	TextConverter converter(utf8Encoding, latin1Encoding);

	const unsigned char badChars[] = {'a', 'b', 255, 'c', 254, 0};
	std::string badText(reinterpret_cast<const char*>(badChars));

	std::string result;
	std::size_t errors = converter.convert(badText, result);
	assertTrue (errors == 2);
}


void TextConverterTest::testInvalidSequences()
{
	checkDecoding(invalidTexts());
}


void TextConverterTest::testTruncatedSequences()
{
	checkDecoding(truncatedTexts());
}


void TextConverterTest::testUserEncodings()
{
	checkDecoding(userEncodingTexts());
}


void TextConverterTest::checkDecoding(const std::vector<DecodingCase>& cases)
{
	const UTF8Encoding utf8Encoding;
	for (const auto& [encoding, text, expected, expectedErrors]: cases)
	{
		std::string result;
		const std::size_t errors = TextConverter(encoding, utf8Encoding).convert(text, result);
		assertEqual (expected, result);
		assertEqual (expectedErrors, errors);
	}
}


void TextConverterTest::setUp()
{
}


void TextConverterTest::tearDown()
{
}


CppUnit::Test* TextConverterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("TextConverterTest");

	CppUnit_addTest(pSuite, TextConverterTest, testIdentityASCII);
	CppUnit_addTest(pSuite, TextConverterTest, testIdentityUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testUTF8toASCII);
	CppUnit_addTest(pSuite, TextConverterTest, testLatin1toUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testLatin2toUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testLatin9toUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testCP1250toUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testCP1251toUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testCP1252toUTF8);
	CppUnit_addTest(pSuite, TextConverterTest, testFaultyEncoding);
	CppUnit_addTest(pSuite, TextConverterTest, testInvalidBuffer);
	CppUnit_addTest(pSuite, TextConverterTest, testEmptyBuffer);
	CppUnit_addTest(pSuite, TextConverterTest, testStringView);
	CppUnit_addTest(pSuite, TextConverterTest, testErrors);
	CppUnit_addTest(pSuite, TextConverterTest, testInvalidSequences);
	CppUnit_addTest(pSuite, TextConverterTest, testTruncatedSequences);
	CppUnit_addTest(pSuite, TextConverterTest, testUserEncodings);

	return pSuite;
}
