//
// StreamConverterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "StreamConverterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/StreamConverter.h"
#include "Poco/ASCIIEncoding.h"
#include "Poco/Latin1Encoding.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/StreamCopier.h"
#include <sstream>
#include <type_traits>


using Poco::InputStreamConverter;
using Poco::OutputStreamConverter;
using Poco::StreamConverterBuf;
using Poco::StreamConverterIOS;
using Poco::Latin1Encoding;
using Poco::UTF8Encoding;
using Poco::ASCIIEncoding;
using Poco::StreamCopier;
using Poco::TextEncoding;


static_assert(std::is_constructible_v<InputStreamConverter, std::istream&, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<InputStreamConverter, std::istream&, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<InputStreamConverter, std::istream&, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<InputStreamConverter, std::istream&, UTF8Encoding, ASCIIEncoding>);

static_assert(std::is_constructible_v<OutputStreamConverter, std::ostream&, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<OutputStreamConverter, std::ostream&, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<OutputStreamConverter, std::ostream&, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<OutputStreamConverter, std::ostream&, UTF8Encoding, ASCIIEncoding>);

static_assert(std::is_constructible_v<StreamConverterBuf, std::istream&, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterBuf, std::istream&, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterBuf, std::istream&, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<StreamConverterBuf, std::istream&, UTF8Encoding, ASCIIEncoding>);

static_assert(std::is_constructible_v<StreamConverterBuf, std::ostream&, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterBuf, std::ostream&, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterBuf, std::ostream&, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<StreamConverterBuf, std::ostream&, UTF8Encoding, ASCIIEncoding>);

static_assert(std::is_constructible_v<StreamConverterIOS, std::istream&, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterIOS, std::istream&, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterIOS, std::istream&, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<StreamConverterIOS, std::istream&, UTF8Encoding, ASCIIEncoding>);

static_assert(std::is_constructible_v<StreamConverterIOS, std::ostream&, const UTF8Encoding&, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterIOS, std::ostream&, UTF8Encoding, const ASCIIEncoding&>);
static_assert(!std::is_constructible_v<StreamConverterIOS, std::ostream&, const UTF8Encoding&, ASCIIEncoding>);
static_assert(!std::is_constructible_v<StreamConverterIOS, std::ostream&, UTF8Encoding, ASCIIEncoding>,
	"stream converters must not accept temporary encodings, as they would dangle");


namespace
{
	class FaultyEncoding: public Latin1Encoding
		/// Always returns the given negative length, as a faulty
		/// encoding could.
	{
	public:
		explicit FaultyEncoding(int n): _n(n)
		{
		}

		int queryConvert(const unsigned char*, int) const override
		{
			return _n;
		}

		int sequenceLength(const unsigned char*, int) const override
		{
			return _n;
		}

	private:
		int _n;
	};


	class GrowingEncoding: public Latin1Encoding
		/// Always asks for one byte more than it is given, as a faulty
		/// encoding could.
	{
	public:
		int queryConvert(const unsigned char*, int length) const override
		{
			return -length - 1;
		}
	};


	class LongOutputEncoding: public Latin1Encoding
		/// Returns a sequence length larger than the given buffer, as a faulty
		/// encoding could.
	{
	public:
		using Latin1Encoding::convert;

		int convert(int, unsigned char*, int) const override
		{
			return TextEncoding::MAX_SEQUENCE_LENGTH + 1;
		}
	};
}


StreamConverterTest::StreamConverterTest(const std::string& name): CppUnit::TestCase(name)
{
}


StreamConverterTest::~StreamConverterTest()
{
}


void StreamConverterTest::testIdentityASCIIIn()
{
	ASCIIEncoding encoding;

	std::istringstream istr1("");
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, encoding, encoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertTrue (ostr1.str() == "");
	assertTrue (converter1.errors() == 0);

	std::istringstream istr2("foo bar");
	std::ostringstream ostr2;
	InputStreamConverter converter2(istr2, encoding, encoding);
	StreamCopier::copyStream(converter2, ostr2);
	assertTrue (ostr2.str() == "foo bar");
	assertTrue (converter2.errors() == 0);

	std::istringstream istr3("x");
	std::ostringstream ostr3;
	InputStreamConverter converter3(istr3, encoding, encoding);
	StreamCopier::copyStream(converter3, ostr3);
	assertTrue (ostr3.str() == "x");
	assertTrue (converter3.errors() == 0);
}


void StreamConverterTest::testIdentityASCIIOut()
{
	ASCIIEncoding encoding;

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, encoding, encoding);
	converter1 << "";
	assertTrue (ostr1.str() == "");
	assertTrue (converter1.errors() == 0);

	std::ostringstream ostr2;
	OutputStreamConverter converter2(ostr2, encoding, encoding);
	converter2 << "foo bar";
	assertTrue (ostr2.str() == "foo bar");
	assertTrue (converter2.errors() == 0);

	std::ostringstream ostr3;
	OutputStreamConverter converter3(ostr3, encoding, encoding);
	converter3 << "x";
	assertTrue (ostr3.str() == "x");
	assertTrue (converter3.errors() == 0);
}


void StreamConverterTest::testIdentityUTF8In()
{
	UTF8Encoding encoding;

	std::istringstream istr1("");
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, encoding, encoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertTrue (ostr1.str() == "");
	assertTrue (converter1.errors() == 0);

	std::istringstream istr2("foo bar");
	std::ostringstream ostr2;
	InputStreamConverter converter2(istr2, encoding, encoding);
	StreamCopier::copyStream(converter2, ostr2);
	assertTrue (ostr2.str() == "foo bar");
	assertTrue (converter2.errors() == 0);

	std::istringstream istr3("x");
	std::ostringstream ostr3;
	InputStreamConverter converter3(istr3, encoding, encoding);
	StreamCopier::copyStream(converter3, ostr3);
	assertTrue (ostr3.str() == "x");
	assertTrue (converter3.errors() == 0);

	const unsigned char greek[] = {0x20, 0xce, 0xba, 0xe1, 0xbd, 0xb9, 0xcf, 0x83, 0xce, 0xbc, 0xce, 0xb5, 0x20, 0x00};
	std::string text((const char*) greek);

	std::istringstream istr4(text);
	std::ostringstream ostr4;
	InputStreamConverter converter4(istr4, encoding, encoding);
	StreamCopier::copyStream(converter4, ostr4);
	assertTrue (ostr4.str() == text);
	assertTrue (converter4.errors() == 0);

	const unsigned char supp[] = {0x41, 0x42, 0xf0, 0x90, 0x82, 0xa4, 0xf0, 0xaf, 0xa6, 0xa0, 0xf0, 0xaf, 0xa8, 0x9d, 0x00};
	std::string text2((const char*) supp);

	std::istringstream istr5(text2);
	std::ostringstream ostr5;
	InputStreamConverter converter5(istr5, encoding, encoding);
	StreamCopier::copyStream(converter5, ostr5);
	assertTrue (ostr5.str() == text2);
	assertTrue (converter5.errors() == 0);


}


void StreamConverterTest::testIdentityUTF8Out()
{
	UTF8Encoding encoding;

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, encoding, encoding);
	converter1 << "";
	assertTrue (ostr1.str() == "");
	assertTrue (converter1.errors() == 0);

	std::ostringstream ostr2;
	OutputStreamConverter converter2(ostr2, encoding, encoding);
	converter2 << "foo bar";
	assertTrue (ostr2.str() == "foo bar");
	assertTrue (converter2.errors() == 0);

	std::ostringstream ostr3;
	OutputStreamConverter converter3(ostr3, encoding, encoding);
	converter3 << "x";
	assertTrue (ostr3.str() == "x");
	assertTrue (converter3.errors() == 0);

	const unsigned char greek[] = {0x20, 0xce, 0xba, 0xe1, 0xbd, 0xb9, 0xcf, 0x83, 0xce, 0xbc, 0xce, 0xb5, 0x20, 0x00};
	std::string text((const char*) greek);

	std::ostringstream ostr4;
	OutputStreamConverter converter4(ostr4, encoding, encoding);
	converter4 << text;
	assertTrue (ostr4.str() == text);
	assertTrue (converter4.errors() == 0);
}


void StreamConverterTest::testUTF8toASCIIIn()
{
	UTF8Encoding utf8Encoding;
	ASCIIEncoding asciiEncoding;

	const unsigned char greek[] = {0x20, 0xce, 0xba, 0xe1, 0xbd, 0xb9, 0xcf, 0x83, 0xce, 0xbc, 0xce, 0xb5, 0x20, 0x41, 0x42, 0x00};
	std::string text((const char*) greek);

	std::istringstream istr1(text);
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, utf8Encoding, asciiEncoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertTrue (ostr1.str() == " ????? AB");
	assertTrue (converter1.errors() == 0);

	std::istringstream istr2("abcde");
	std::ostringstream ostr2;
	InputStreamConverter converter2(istr2, utf8Encoding, asciiEncoding);
	StreamCopier::copyStream(converter2, ostr2);
	assertTrue (ostr2.str() == "abcde");
	assertTrue (converter2.errors() == 0);
}


void StreamConverterTest::testUTF8toASCIIOut()
{
	UTF8Encoding utf8Encoding;
	ASCIIEncoding asciiEncoding;

	const unsigned char greek[] = {0x20, 0xce, 0xba, 0xe1, 0xbd, 0xb9, 0xcf, 0x83, 0xce, 0xbc, 0xce, 0xb5, 0x20, 0x41, 0x42, 0x00};
	std::string text((const char*) greek);

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, utf8Encoding, asciiEncoding);
	converter1 << text;
	assertTrue (ostr1.str() == " ????? AB");
	assertTrue (converter1.errors() == 0);

	std::ostringstream ostr2;
	OutputStreamConverter converter2(ostr2, utf8Encoding, asciiEncoding);
	converter2 << "abcde";
	assertTrue (ostr2.str() == "abcde");
	assertTrue (converter2.errors() == 0);
}


void StreamConverterTest::testLatin1toUTF8In()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;

	const unsigned char latin1Chars[] = {'g', 252, 'n', 't', 'e', 'r', 0};
	const unsigned char utf8Chars[]   = {'g', 195, 188, 'n', 't', 'e', 'r', 0};
	std::string latin1Text((const char*) latin1Chars);
	std::string utf8Text((const char*) utf8Chars);

	std::istringstream istr1(latin1Text);
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, latin1Encoding, utf8Encoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertTrue (ostr1.str() == utf8Text);
	assertTrue (converter1.errors() == 0);
}


void StreamConverterTest::testLatin1toUTF8Out()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;

	const unsigned char latin1Chars[] = {'g', 252, 'n', 't', 'e', 'r', 0};
	const unsigned char utf8Chars[]   = {'g', 195, 188, 'n', 't', 'e', 'r', 0};
	std::string latin1Text((const char*) latin1Chars);
	std::string utf8Text((const char*) utf8Chars);

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, latin1Encoding, utf8Encoding);
	converter1 << latin1Text;
	assertTrue (ostr1.str() == utf8Text);
	assertTrue (converter1.errors() == 0);
}


void StreamConverterTest::testErrorsIn()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;

	const unsigned char badChars[] = {'a', 'b', 255, 'c', 254, 0};
	std::string badText((const char*) badChars);

	std::istringstream istr1(badText);
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, utf8Encoding, latin1Encoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertTrue (converter1.errors() == 2);
}


void StreamConverterTest::testErrorsOut()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;

	const unsigned char badChars[] = {'a', 'b', 255, 'c', 254, 0};
	std::string badText((const char*) badChars);

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, utf8Encoding, latin1Encoding);
	converter1 << badText;
	assertTrue (converter1.errors() == 1);
}


void StreamConverterTest::testTruncatedIn()
{
	UTF8Encoding utf8Encoding;

	// A complete three-byte sequence, then the first two bytes of another one.
	std::istringstream istr1("\xE2\x82\xAC\xE2\x82");
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, utf8Encoding, utf8Encoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertEqual (ostr1.str(), "\xE2\x82\xAC?");
	assertEqual (converter1.errors(), 1);
}


void StreamConverterTest::testErrorRecoveryOut()
{
	UTF8Encoding utf8Encoding;
	Latin1Encoding latin1Encoding;

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, utf8Encoding, latin1Encoding);
	converter1 << "a\xFF";
	assertTrue (converter1.bad());
	converter1.clear();
	converter1 << "bc";
	assertTrue (converter1.good());
	assertEqual (ostr1.str(), "abc");
	assertEqual (converter1.errors(), 1);

	// Every invalid byte is an error of its own.
	for (int i = 0; i < 10; ++i)
	{
		converter1 << "\xFF";
		converter1.clear();
	}
	converter1 << "d";
	assertEqual (ostr1.str(), "abcd");
	assertEqual (converter1.errors(), 11);
}


void StreamConverterTest::testFaultyEncodingIn()
{
	FaultyEncoding faultyEncoding(-2);
	Latin1Encoding latin1Encoding;

	std::istringstream istr1("abcdef");
	std::ostringstream ostr1;
	InputStreamConverter converter1(istr1, faultyEncoding, latin1Encoding);
	StreamCopier::copyStream(converter1, ostr1);
	assertEqual (ostr1.str(), "???");
	assertEqual (converter1.errors(), 3);

	FaultyEncoding longEncoding(-TextEncoding::MAX_SEQUENCE_LENGTH - 1);
	std::istringstream istr2(std::string(TextEncoding::MAX_SEQUENCE_LENGTH + 1, 'a'));
	InputStreamConverter converter2(istr2, longEncoding, latin1Encoding);
	assertEqual (converter2.get(), std::char_traits<char>::eof());
	assertTrue (converter2.bad());

	// The output encoding returns more bytes than the buffer holds, also
	// when the caller clears the stream state and reads again.
	LongOutputEncoding longOutputEncoding;
	std::istringstream istr3("abcdefgh");
	InputStreamConverter converter3(istr3, latin1Encoding, longOutputEncoding);
	for (int i = 0; i < TextEncoding::MAX_SEQUENCE_LENGTH + 2; ++i)
	{
		assertEqual (converter3.get(), std::char_traits<char>::eof());
		assertTrue (converter3.bad());
		converter3.clear();
	}
}


void StreamConverterTest::testFaultyEncodingOut()
{
	FaultyEncoding faultyEncoding(-2);
	Latin1Encoding latin1Encoding;

	std::ostringstream ostr1;
	OutputStreamConverter converter1(ostr1, faultyEncoding, latin1Encoding);
	converter1 << "ab";
	assertTrue (converter1.bad());
	assertEqual (converter1.errors(), 1);
	converter1.clear();
	converter1 << "cd";
	assertEqual (converter1.errors(), 2);
	assertEqual (ostr1.str(), "");

	FaultyEncoding longEncoding(-TextEncoding::MAX_SEQUENCE_LENGTH - 1);
	std::ostringstream ostr2;
	OutputStreamConverter converter2(ostr2, longEncoding, latin1Encoding);
	for (int i = 0; i < TextEncoding::MAX_SEQUENCE_LENGTH + 2; ++i)
	{
		converter2 << "a";
		assertTrue (converter2.bad());
		converter2.clear();
	}
	assertEqual (converter2.errors(), TextEncoding::MAX_SEQUENCE_LENGTH + 2);
	assertEqual (ostr2.str(), "");

	// The encoding asks for more bytes until the request no longer fits
	// into the buffer; the sequence is then an error.
	GrowingEncoding growingEncoding;
	std::ostringstream ostr3;
	OutputStreamConverter converter3(ostr3, growingEncoding, latin1Encoding);
	for (int i = 0; i < 3; ++i)
	{
		converter3 << std::string(TextEncoding::MAX_SEQUENCE_LENGTH, 'a');
		assertTrue (converter3.bad());
		assertEqual (converter3.errors(), i + 1);
		converter3.clear();
	}
	assertEqual (ostr3.str(), "");
}


void StreamConverterTest::setUp()
{
}


void StreamConverterTest::tearDown()
{
}


CppUnit::Test* StreamConverterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("StreamConverterTest");

	CppUnit_addTest(pSuite, StreamConverterTest, testIdentityASCIIIn);
	CppUnit_addTest(pSuite, StreamConverterTest, testIdentityASCIIOut);
	CppUnit_addTest(pSuite, StreamConverterTest, testIdentityUTF8In);
	CppUnit_addTest(pSuite, StreamConverterTest, testIdentityUTF8Out);
	CppUnit_addTest(pSuite, StreamConverterTest, testUTF8toASCIIIn);
	CppUnit_addTest(pSuite, StreamConverterTest, testUTF8toASCIIOut);
	CppUnit_addTest(pSuite, StreamConverterTest, testLatin1toUTF8In);
	CppUnit_addTest(pSuite, StreamConverterTest, testLatin1toUTF8Out);
	CppUnit_addTest(pSuite, StreamConverterTest, testErrorsIn);
	CppUnit_addTest(pSuite, StreamConverterTest, testErrorsOut);
	CppUnit_addTest(pSuite, StreamConverterTest, testTruncatedIn);
	CppUnit_addTest(pSuite, StreamConverterTest, testErrorRecoveryOut);
	CppUnit_addTest(pSuite, StreamConverterTest, testFaultyEncodingIn);
	CppUnit_addTest(pSuite, StreamConverterTest, testFaultyEncodingOut);

	return pSuite;
}
