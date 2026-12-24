//
// HTTPRequestTest.h
//
// Definition of the HTTPRequestTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPRequestTest_INCLUDED
#define HTTPRequestTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class HTTPRequestTest: public CppUnit::TestCase
{
public:
	explicit HTTPRequestTest(const std::string& name);
	~HTTPRequestTest() override;

	void testWrite1();
	void testWrite2();
	void testWrite3();
	void testWrite4();
	void testRead1();
	void testRead2();
	void testRead3();
	void testRead4();
	void testInvalid1();
	void testInvalid2();
	void testInvalid3();
	void testInvalidControlCharacter();
	void testLineEnds();
	void testCookies();
	void testCookiesNotDecoded();
	void testReadNoAutoDecode();
	void testTooManyCookies();
	void testWriteInvalid();
	void testWhiteSpaceLimit();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HTTPRequestTest_INCLUDED
