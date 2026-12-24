//
// RemotingTest.h
//
// Definition of the RemotingTest class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingTest_INCLUDED
#define RemotingTest_INCLUDED


#include "Poco/RemotingNG/RemotingNG.h"
#include "CppUnit/TestCase.h"
#include "ITester.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/SharedPtr.h"
#include "Poco/Event.h"


class GuardedTester;
class DerivedTester;


class RemotingTest: public CppUnit::TestCase
{
public:
	explicit RemotingTest(const std::string& name);
	~RemotingTest() override;
	
	void testRegistration();
	void testInt();
	void testEnum1();
	void testEnum2();
	void testNested();
	void testStruct1();
	void testStruct2();
	void testStruct3();
	void testStruct4();
	void testStruct5();
	void testClass1();
	void testPtr();
	void testStruct1Vec();
	void testOneWay();
	void testFault();
	void testAuthenticatedGoodCredentials();
	void testAuthenticatedNoCredentials();
	void testAuthenticatedBadCredentials();
	void testAuthenticationReplyState();
	void testAuthenticatedUpdatedCredentials();
	void testAuthenticatedGoodSCRAMCredentials();
	void testAuthenticatedNoSCRAMCredentials();
	void testAuthenticatedBadSCRAMCredentials();
	void testAuthenticatedUpdatedSCRAMCredentials();
	void testAuthenticatedMultipleSCRAMCredentials();
	void testSCRAMConversationOtherConnection();
	void testSCRAMClientRefusesLowIterationCount();
	void testSCRAMClientLowerMinimumIterationCount();
	void testSCRAMClientAuthenticatesAgainAfterBadCredentials();
	void testPermission();
	void testNoPermission();
	void testTimeout();
	void testEvent();
	void testOneWayEvent();
	void testVoidEvent();
	void testEventPercentEncodedObjectPath();
	void testEventUnsubscribeBeforeReply();
	void testEventUnsubscribeOrder();
	void testEventUnsubscribeNoThread();
	void testEventSubscriptionOtherEndpoint();
	void testEventSubscriptionRenewedOnNewConnection();
	void testEventListenersSharingConnection();
	void testEventToServerListener();
	void testEventSubscriberURIAtFrameLimit();
	void testEventSubscriberURITooLong();
	void testEventSubscriptionFailureLeavesNoSubscription();
	void testEventSubscriptionFailureNotRenewed();
	void testEventUnsubscribeFailureLeavesNoSubscription();
	void testServiceWithoutRemoteEvents();
	void testEventOfServiceWithLocalBase();
	void testEventSubscriptionNeedsAuthentication();
	void testEventSubscriptionAuthenticated();
	void testEventSubscriptionNeedsPermission();
	void testEventSubscriptionPermissionWithoutAuthorizer();
	void testEventSubscriptionOtherListener();
	void testEventSubscriptionPermissionOfAnyCredentials();
	void testEventUnsubscribeFromOtherConnectionRefused();
	void testEventSubscribeFromOtherConnectionRefused();
	void testEventSubscriptionTakenWithEqualCredentials();
	void testEventSubscriptionKeptFromOtherCredentials();
	void testEventSubscriptionKeptFromEmptyCredentials();
	void testEventListenerAuthenticatesSubscription();
	void testEventListenerAuthenticationRefused();
	void testEventListenerAuthenticatesAfterReconnect();
	void testEventRenewalAuthenticatesBesideRequests();
	void testEventSubscriptionAuthorizationContext();
	void testEventSubscriptionAuthorizesResolvedObject();
	void testEventSubscriptionAuthorizesDecodedObjectId();
	void testEventSubscriptionOfClosedConnectionGetsNoEvents();
	void testEventSubscriptionOfClosingConnectionGetsNoEvents();
	void testEventUnsubscribeAfterRefusalNotWarned();
	void testEventSubscriptionRefusalWarningsLimited();
	void testEventUnsubscribeAuthenticationFailureLeavesNoSubscriber();
	void testEventUnsubscribeWithEqualCredentialsAccepted();
	void testEventListenerUsesCredentialsSetLater();
	void testEventListenerUsesReplacedCredentials();
	void testEventListenerAuthenticatesBeforeUnsubscribe();
	void testEventSubscriptionPermissionCheckedUpToLimit();
	void testEventSubscriptionPermissionRefusedAboveLimit();
	void testEventSubscriptionAuthenticatedAboveLimit();
	void testEventSubscriptionRefusalLogsNoControlCharacters();
	void testEventSubscriberURIUnguessable();
	void testGeneratedEventDispatcherNeedsPermission();
	void testGeneratedEventSubscriberAuthenticatesSubscription();
	void testCredentialsStoreAddsEqualCredentialsOnce();
	void testCredentialsStoreSharesCredentials();
	void testCredentialsStoreLooksUpEqualCredentialsUpToLimit();
	void testInheritedEventNeedsAuthentication();
	void testInheritedMethodNeedsAuthentication();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

protected:
	void testInt(ITester::Ptr pTester);
	void testEnum1(ITester::Ptr pTester);
	void testEnum2(ITester::Ptr pTester);
	void testNested(ITester::Ptr pTester);
	void testStruct1(ITester::Ptr pTester);
	void testStruct2(ITester::Ptr pTester);
	void testStruct3(ITester::Ptr pTester);
	void testStruct4(ITester::Ptr pTester);
	void testStruct5(ITester::Ptr pTester);
	void testClass1(ITester::Ptr pTester);
	void testPtr(ITester::Ptr pTester);
	void testStruct1Vec(ITester::Ptr pTester);

	virtual ITester::Ptr createProxy(const std::string& uri);

	void onEvent(const void* pSender, std::string& arg);

	void onEventHeld(const void* pSender, std::string& arg);
		/// Takes the event and keeps its reply back until _proceed is set.

	void onVoidEvent(const void* pSender);

protected:
	std::string _listener;
	std::string _objectURI;
	Poco::RemotingNG::TCP::Listener::Ptr _pListener;
	std::string _eventArg;
	Poco::Event _eventReceived;
	Poco::Event _proceed;

private:
	void checkEvent(const std::string& proxyURI);
		/// Subscribes to testEvent through a proxy for proxyURI, fires the
		/// event, checks that it arrives and unsubscribes.

	void registerRestrictedTester(const std::string& permission, const std::string& objectId = "RestrictedTester");
		/// Registers a Tester with the given object ID, whose events go only to an
		/// authenticated subscriber or, if a permission is given, only to a
		/// subscriber with that permission.

	Poco::SharedPtr<GuardedTester> registerGuardedTester();
		/// Registers a GuardedTester as "TheGuardedTester", with events
		/// enabled, and returns its service object.

	Poco::SharedPtr<DerivedTester> registerDerivedTester();
		/// Registers a DerivedTester as "TheDerivedTester", with events
		/// enabled, and returns its service object.

	std::string _restrictedURI;
	std::string _guardedURI;
	std::string _derivedURI;
};


class RemotingTestCompressed: public RemotingTest
{
public:
	explicit RemotingTestCompressed(const std::string& name);
	~RemotingTestCompressed() override;

	ITester::Ptr createProxy(const std::string& uri) override;

	static CppUnit::Test* suite();
};


#endif // RemotingTest_INCLUDED
