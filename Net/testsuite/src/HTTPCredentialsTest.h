//
// HTTPCredentialsTest.h
//
// Definition of the HTTPCredentialsTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPCredentialsTest_INCLUDED
#define HTTPCredentialsTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class HTTPCredentialsTest: public CppUnit::TestCase
{
public:
	explicit HTTPCredentialsTest(const std::string& name);
	~HTTPCredentialsTest() override;

	void testBasicCredentials();
	void testProxyBasicCredentials();
	void testBadCredentials();
	void testBasicCredentialsNoPadding();
	void testAuthenticationParams();
	void testAuthenticationParamsMultipleHeaders();
	void testAuthenticationParamsQuoting();
	void testDigestCredentialsQuotedChallenge();
	void testDigestCredentials();
	void testDigestCredentialsQoP();
	void testDigestCredentialsQoPSHA256();
	void testCredentialsBasic();
	void testProxyCredentialsBasic();
	void testCredentialsDigest();
	void testCredentialsDigestMultipleHeaders();
	void testProxyCredentialsDigest();
	void testExtractCredentials();
	void testIsSameOrigin();
	void testVerifyAuthInfo();
	void testVerifyAuthInfoQoP();
	void testVerifyAuthInfoQoPSHA256();
	void testVerifyAuthInfoUnsupportedQoP();
	void testIsAlgorithmSupported();
	void testCreateNonce();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HTTPCredentialsTest_INCLUDED
