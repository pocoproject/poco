//
// OAuthTest.h
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef OAuthTest_INCLUDED
#define OAuthTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class OAuthTest: public CppUnit::TestCase
{
public:
	OAuthTest() = delete;
	explicit OAuthTest(const std::string& name);
	~OAuthTest() override;

	void testAuthorizationCodeFlow();
	void testResourceMetadataDiscovery();
	void testServerMetadataDiscovery();
	void testMetadataRefused();
	void testChallenges();
	void testRegistration();
	void testTokenEndpointAuthentication();
	void testScopes();
	void testStepUp();
	void testAuthorizationLimit();
	void testAuthorizationResponse();
	void testIssuerOfResponse();
	void testRefresh();
	void testLocalHostOnlyForLocalEndpoints();
	void testLocalHostSpellings();
	void testPrivateNetwork();
	void testAddressRuleAtEveryURL();
	void testNamesResolved();
	void testUnresolvedHostIsNotLocal();
	void testLocalHostWithoutProxy();
	void testRefreshTokenStaysWithItsIssuer();
	void testRefreshFailures();
	void testRequestsRefusedAtOnce();
	void testExpiry();
	void testRequestDeadline();
	void testServerChange();
	void testTokensKept();
	void testClientForgotten();
	void testRegistrationKept();
	void testTokensSetMeanwhile();
	void testAnswerCutShort();
	void testResourceOfEndpoint();
	void testParamsRefused();
	void testWithoutOAuthClient();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // OAuthTest_INCLUDED
