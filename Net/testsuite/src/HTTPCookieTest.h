//
// HTTPCookieTest.h
//
// Definition of the HTTPCookieTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPCookieTest_INCLUDED
#define HTTPCookieTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/DateTime.h"
#include "CppUnit/TestCase.h"


class HTTPCookieTest: public CppUnit::TestCase
{
public:
	explicit HTTPCookieTest(const std::string& name);
	~HTTPCookieTest() override;

	void testCookie();
	void testEscape();
	void testUnescape();
	void testExpiryFuture();
	void testExpiryPast();
	void testCookieExpiry(Poco::DateTime expiryTime);
	void testIgnoreExtraAttributes();
	void testRFC2109AttributesIgnored();
	void testAttributeNameAsCookieName();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HTTPCookieTest_INCLUDED
