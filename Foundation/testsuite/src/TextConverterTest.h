//
// TextConverterTest.h
//
// Definition of the TextConverterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TextConverterTest_INCLUDED
#define TextConverterTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <vector>


struct DecodingCase;


class TextConverterTest: public CppUnit::TestCase
{
public:
	explicit TextConverterTest(const std::string& name);
	~TextConverterTest() override;

	void testIdentityASCII();
	void testIdentityUTF8();
	void testUTF8toASCII();
	void testLatin1toUTF8();
	void testLatin2toUTF8();
	void testLatin9toUTF8();
	void testCP1250toUTF8();
	void testCP1251toUTF8();
	void testCP1252toUTF8();
	void testFaultyEncoding();
	void testInvalidBuffer();
	void testEmptyBuffer();
	void testStringView();
	void testErrors();
	void testInvalidSequences();
	void testTruncatedSequences();
	void testUserEncodings();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void checkDecoding(const std::vector<DecodingCase>& cases);
};


#endif // TextConverterTest_INCLUDED
