//
// OAuth10CredentialsTest.h
//
// Definition of the OAuth10CredentialsTest class.
//
// Copyright (c) 2014, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef OAuth10CredentialsTest_INCLUDED
#define OAuth10CredentialsTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class OAuth10CredentialsTest: public CppUnit::TestCase
{
public:
	explicit OAuth10CredentialsTest(const std::string& name);
	~OAuth10CredentialsTest() override;

	void testCallback();
	void testParams();
	void testRealm();
	void testPlaintext();
	void testVerify();
	void testVerifyPlaintext();
	void testVerifyRepeatedParameter();
	void testVerifyRepeatedParameterRoundTrip();
	void testPercentEncodedPath();
	void testNonce();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // OAuth10CredentialsTest_INCLUDED
