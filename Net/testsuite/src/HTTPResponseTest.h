//
// HTTPResponseTest.h
//
// Definition of the HTTPResponseTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPResponseTest_INCLUDED
#define HTTPResponseTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class HTTPResponseTest: public CppUnit::TestCase
{
public:
	explicit HTTPResponseTest(const std::string& name);
	~HTTPResponseTest() override;

	void testWrite1();
	void testWrite2();
	void testRead1();
	void testRead2();
	void testRead3();
	void testReadNoAutoDecode();
	void testInvalid1();
	void testInvalid2();
	void testInvalid3();
	void testInvalidControlCharacter();
	void testHeaderEnd();
	void testNonNumericStatus();
	void testStatusNotThreeDigits();
	void testStatusBelow100();
	void testStatusWithoutEnumerator();
	void testCookies();
	void testReplaceCookie();
	void testRemoveCookie();
	void testCookieWithoutName();
	void testWriteInvalid();
	void testKeepAliveTimeout();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HTTPResponseTest_INCLUDED
