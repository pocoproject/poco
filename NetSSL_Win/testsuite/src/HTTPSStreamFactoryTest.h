//
// HTTPSStreamFactoryTest.h
//
// Definition of the HTTPSStreamFactoryTest class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPSStreamFactoryTest_INCLUDED
#define HTTPSStreamFactoryTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class HTTPSStreamFactoryTest: public CppUnit::TestCase
{
public:
	explicit HTTPSStreamFactoryTest(const std::string& name);
	~HTTPSStreamFactoryTest() override;

	void testNoRedirect();
	void testEmptyPath();
	void testRedirect();
	void testRedirectToOtherSchemeRejected();
	void testRedirectCredentials();
	void testProxy();
	void testError();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HTTPSStreamFactoryTest_INCLUDED
