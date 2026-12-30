//
// TextEncodingTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TextEncodingTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/TextEncoding.h"
#include "Poco/Latin1Encoding.h"
#include "Poco/Latin2Encoding.h"
#include "Poco/Latin9Encoding.h"
#include "Poco/Windows1250Encoding.h"
#include "Poco/Windows1251Encoding.h"
#include "Poco/Windows1252Encoding.h"
#include "Poco/UTF16Encoding.h"
#include "Poco/UTF8Encoding.h"
#include <string>
#include <vector>


using namespace Poco;


TextEncodingTest::TextEncodingTest(const std::string& name): CppUnit::TestCase(name)
{
}


TextEncodingTest::~TextEncodingTest() = default;


void TextEncodingTest::testTextEncoding()
{
	TextEncoding& utf8 = TextEncoding::byName("utf8");
	assertTrue (std::string("UTF-8") == utf8.canonicalName());

	TextEncoding& latin1 = TextEncoding::byName("latin1");
	assertTrue (std::string("ISO-8859-1") == latin1.canonicalName());

	TextEncoding& latin2 = TextEncoding::byName("latin2");
	assertTrue (std::string("ISO-8859-2") == latin2.canonicalName());

	TextEncoding& latin9 = TextEncoding::byName("latin9");
	assertTrue (std::string("ISO-8859-15") == latin9.canonicalName());

	TextEncoding& cp1250 = TextEncoding::byName("CP1250");
	assertTrue (std::string("windows-1250") == cp1250.canonicalName());

	TextEncoding& cp1251 = TextEncoding::byName("CP1251");
	assertTrue (std::string("windows-1251") == cp1251.canonicalName());

	TextEncoding& cp1252 = TextEncoding::byName("CP1252");
	assertTrue (std::string("windows-1252") == cp1252.canonicalName());


	TextEncoding& glob = TextEncoding::global();
	assertTrue (std::string("UTF-8") == glob.canonicalName());

	TextEncoding::global(new Latin1Encoding);
	TextEncoding& glob2 = TextEncoding::global();
	assertTrue (std::string("ISO-8859-1") == glob2.canonicalName());

	TextEncoding::global(new Latin2Encoding);
	TextEncoding& glob3 = TextEncoding::global();
	assertTrue (std::string("ISO-8859-2") == glob3.canonicalName());

	TextEncoding::global(new Latin9Encoding);
	TextEncoding& glob4 = TextEncoding::global();
	assertTrue (std::string("ISO-8859-15") == glob4.canonicalName());

	TextEncoding::global(new Windows1250Encoding);
	TextEncoding& glob5 = TextEncoding::global();
	assertTrue (std::string("windows-1250") == glob5.canonicalName());

	TextEncoding::global(new Windows1251Encoding);
	TextEncoding& glob6 = TextEncoding::global();
	assertTrue (std::string("windows-1251") == glob6.canonicalName());

	TextEncoding::global(new Windows1252Encoding);
	TextEncoding& glob7 = TextEncoding::global();
	assertTrue (std::string("windows-1252") == glob7.canonicalName());

	TextEncoding::global(new UTF8Encoding);
	TextEncoding& glob8 = TextEncoding::global();
	assertTrue (std::string("UTF-8") == glob8.canonicalName());
}


void TextEncodingTest::testSequenceLengthUTF8()
{
	const struct
	{
		std::string bytes;
		int expected;
	} cases[] =
	{
		// valid
		{"a", 1},
		{"\xC3\xA4" "a", 2},
		{"\xE2\x82\xAC" "a", 3},
		{"\xF0\x9F\x98\x80" "a", 4},
		// truncated: the length that the first byte announces
		{"\xC3", 2},
		{"\xE2", 3},
		{"\xE2\x82", 3},
		{"\xF0", 4},
		{"\xF0\x9F\x98", 4},
		// interrupted
		{"\xC3" "a", 1},
		{"\xE2" "ab", 1},
		{"\xE2\x82" "a", 2},
		{"\xE2\x82\xC3\xA4", 2},
		{"\xF0\x9F" "a", 2},
		{"\xF0\x9F\x98" "a", 3},
		// overlong, surrogate, above U+10FFFF, no lead byte
		{"\xC0\x80", 1},
		{"\xC1\xBF", 1},
		{"\xE0\x9F\xBF", 1},
		{"\xF0\x8F\xBF\xBF", 1},
		{"\xED\xA0\x80", 1},
		{"\xF4\x90\x80\x80", 1},
		{"\xF5\x80\x80\x80", 1},
		{"\x80\x80", 1},
		{"\xFF", 1}
	};

	const UTF8Encoding encoding;
	for (const auto& [bytes, expected]: cases)
	{
		assertEqual (expected, encoding.sequenceLength(reinterpret_cast<const unsigned char*>(bytes.data()), static_cast<int>(bytes.size())));
	}
	assertEqual (-1, encoding.sequenceLength(nullptr, 0));
}


void TextEncodingTest::testSequenceLengthUTF16()
{
	const struct
	{
		std::vector<int> units;
		int expected;
	} cases[] =
	{
		{{0x0061, 0x0062}, 2},
		{{0xD83D, 0xDE00}, 4},
		{{0xD83D}, 4},
		{{0xD83D, 0x0061}, 2},
		{{0xD83D, 0xD83D, 0xDE00}, 2},
		{{0xDE00, 0x0061}, 2}
	};

	for (const auto byteOrder: {UTF16Encoding::LITTLE_ENDIAN_BYTE_ORDER, UTF16Encoding::BIG_ENDIAN_BYTE_ORDER})
	{
		const UTF16Encoding encoding(byteOrder);
		for (const auto& [units, expected]: cases)
		{
			std::vector<unsigned char> bytes(2*units.size());
			for (std::size_t i = 0; i < units.size(); ++i)
			{
				encoding.convert(units[i], &bytes[2*i], 2);
			}
			assertEqual (expected, encoding.sequenceLength(bytes.data(), static_cast<int>(bytes.size())));
			assertEqual (-2, encoding.sequenceLength(bytes.data(), 1));
		}
	}
}


void TextEncodingTest::setUp()
{
}


void TextEncodingTest::tearDown()
{
}


CppUnit::Test* TextEncodingTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("TextEncodingTest");

	CppUnit_addTest(pSuite, TextEncodingTest, testTextEncoding);
	CppUnit_addTest(pSuite, TextEncodingTest, testSequenceLengthUTF8);
	CppUnit_addTest(pSuite, TextEncodingTest, testSequenceLengthUTF16);

	return pSuite;
}
