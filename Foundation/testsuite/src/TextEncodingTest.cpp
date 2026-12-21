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
#include "Poco/UTF8Encoding.h"
#include "Poco/UnicodeConverter.h"


using namespace Poco;


TextEncodingTest::TextEncodingTest(const std::string& name): CppUnit::TestCase(name)
{
}


TextEncodingTest::~TextEncodingTest()
{
}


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


void TextEncodingTest::testUTF8EncodeInvalidCodePoints()
{
	UTF8Encoding utf8;
	unsigned char bytes[4];

	// The surrogate code points, which RFC 3629 section 3 excludes from UTF-8.
	// UTF8Encoding::convert() used to write three bytes for each of them, which
	// UTF8Encoding::isLegal() and UTF8Encoding::convert(const unsigned char*)
	// then refuse: U+D800 became ED A0 80.
	const int surrogates[] = { 0xD800, 0xDBFF, 0xDC00, 0xDFFF };
	for (int ch: surrogates)
	{
		bytes[0] = 0xCC;
		assertTrue (utf8.convert(ch, bytes, 4) == 0);
		assertTrue (bytes[0] == 0xCC);
		assertTrue (utf8.convert(ch, nullptr, 0) == 0);
	}

	// A code point with the sign bit set, as Poco::UTF8::unescape() passes one
	// for an eight digit escape: the lowest byte used to be written on its own,
	// so that the escape of 0x8000003C unescaped to the character '<'.
	bytes[0] = 0xCC;
	assertTrue (utf8.convert(-1, bytes, 4) == 0);
	assertTrue (utf8.convert(static_cast<int>(0x8000003Cu), bytes, 4) == 0);
	assertTrue (bytes[0] == 0xCC);

	// The code points next to the excluded range keep their encoding.
	assertTrue (utf8.convert(0xD7FF, bytes, 4) == 3);
	assertTrue (bytes[0] == 0xED && bytes[1] == 0x9F && bytes[2] == 0xBF);
	assertTrue (utf8.convert(0xE000, bytes, 4) == 3);
	assertTrue (bytes[0] == 0xEE && bytes[1] == 0x80 && bytes[2] == 0x80);
	assertTrue (utf8.convert(0x10FFFF, bytes, 4) == 4);
	assertTrue (utf8.convert(0x110000, bytes, 4) == 0);

	// A UTF-16 half that no pair completes reaches the UTF-8 encoder as a code
	// point; it now becomes the default character instead of ED B0 80.
	const Poco::UTF16String half(1, static_cast<Poco::UTF16Char>(0xDC00));
	std::string converted;
	UnicodeConverter::convert(half, converted);
	assertTrue (converted == "?");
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
	CppUnit_addTest(pSuite, TextEncodingTest, testUTF8EncodeInvalidCodePoints);

	return pSuite;
}
