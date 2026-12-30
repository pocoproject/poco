//
// OAuthTest.h
//
// Definition of the OAuthTest class, the tests of the OAuth client.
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
	void testIssuerEndingInSlash();
	void testEscapesInMetadataURLs();
	void testQueryInMetadataURLs();
	void testResourceCoversEndpoint();
	void testMetadataUnavailable();
	void testMetadataBehindGateway();
	void testMetadataRefused();
	void testChallenges();
	void testRegistration();
	void testApplicationType();
	void testRegisteredScopes();
	void testScopeNotRegistered();
	void testWidenedClientUnknown();
	void testWidenedClientDropped();
	void testWidenedClientOfNoUse();
	void testRedirectURINotRegistered();
	void testRedirectURINotKept();
	void testRedirectURIOfAnyPort();
	void testRefreshOfScopeNotRegistered();
	void testRegistrationRefused();
	void testTokenEndpointAuthentication();
	void testRegistrationWithSecret();
	void testSecretExpiry();
	void testSecretExpired();
	void testSecretExpiredNotRegistered();
	void testUnknownRegisteredMethod();
	void testRefusedConnection();
	void testCancelBeforeSignIn();
	void testScopes();
	void testManyScopes();
	void testParamsByPosition();
	void testConsentPrompt();
	void testConsentForWiderScope();
	void testConsentAfterUnauthorized();
	void testNoConsentForExpiredToken();
	void testConsentAfterSignInWithout();
	void testStepUp();
	void testAuthorizationLimit();
	void testScopeNotGranted();
	void testScopeNotGrantedToOthers();
	void testTokenNotTaken();
	void testTokenExpiredWhenRefused();
	void testTokenExpiredWithoutScope();
	void testForbidden();
	void testStateAndVerifier();
	void testNonce();
	void testAuthorizationResponse();
	void testRefusedPartOfRequest();
	void testRedirectURIWithoutPath();
	void testIssuerOfResponse();
	void testIssuerMissing();
	void testRefresh();
	void testLocalHostOnlyForLocalEndpoints();
	void testLocalHostSpellings();
	void testPrivateNetwork();
	void testAddressInAddress();
	void testAddressRuleAtEveryURL();
	void testNamesResolved();
	void testUnresolvedHostIsNotLocal();
	void testNameResolvedOnce();
	void testAddressesOfName();
	void testNameNotResolved();
	void testAddressOfFactory();
	void testLookupDeadline();
	void testLookupInTimeOfRequest();
	void testTimeOfEachRequest();
	void testLocalHostWithoutProxy();
	void testSessionConnectedByFactory();
	void testRefreshTokenStaysWithItsIssuer();
	void testRefreshFailures();
	void testRefreshTokenKept();
	void testRefreshBlocked();
	void testRenewalBlocked();
	void testRefreshBlockedInBetween();
	void testConcurrentRefreshesBlocked();
	void testConcurrentRefreshBlockedAfterSignIn();
	void testCodeRefused();
	void testRequestsRefusedAtOnce();
	void testExpiry();
	void testRequestDeadline();
	void testSilentHost();
	void testHandshakeDeadline();
	void testLateRequest();
	void testEndOfConnectionDeadline();
	void testLongestTimeout();
	void testServerChange();
	void testTokensKept();
	void testClientForgotten();
	void testClientUnknownInBrowser();
	void testBrowserClosed();
	void testStepUpDeclined();
	void testSignOutDuringRequest();
	void testSignOutAfterRenewal();
	void testNoUserToAsk();
	void testRegistrationKept();
	void testTokensSetMeanwhile();
	void testTokensSetDuringRefresh();
	void testClientSetMeanwhile();
	void testForgetMeanwhile();
	void testForgetEndsWaitingRequest();
	void testAnswerCutShort();
	void testResourceOfEndpoint();
	void testParamsRefused();
	void testWithoutOAuthClient();
	void testScopesAfterRefusal();
	void testAuthorizationResponseWithoutState();
	void testCodeNotShown();
	void testMetadataFailureText();
	void testQueryNotShown();
	void testEndpointRedacted();
	void testLastChallengeReported();
	void testRequireIssuer();
	void testTokenNotSentToAuthorizationServer();
	void testTokenTypeNotBearer();
	void testAnswerWithoutAccessToken();
	void testRegistrationWithoutClientId();
	void testMetadataSizeLimit();
	void testPlainChallengeMethodOnly();
	void testConcurrentRefusals();
	void testRenewal();
	void testRenewalRefused();
	void testRenewalFails();
	void testRenewalAfterFailure();
	void testRenewalMetadata();
	void testRenewalMetadataMoved();
	void testRenewalMetadataGone();
	void testRenewalInLaterRun();
	void testMetadataUnavailableInLaterRun();
	void testMetadataURLOfTokens();
	void testRenewalOtherServer();
	void testRenewalDeadline();
	void testRenewalDuringSignIn();
	void testRenewalBetweenSignIns();
	void testRenewalEnded();
	void testConcurrentRenewals();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // OAuthTest_INCLUDED
