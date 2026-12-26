//
// RemotingTest.h
//
// Definition of the RemotingTest class.
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingTest_INCLUDED
#define RemotingTest_INCLUDED


#include "Poco/RemotingNG/RemotingNG.h"
#include "CppUnit/TestCase.h"
#include "ITester.h"
#include "IAuthTester.h"
#include "Poco/RemotingNG/REST/Listener.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/SharedPtr.h"


class RemotingTest: public CppUnit::TestCase
{
public:
	explicit RemotingTest(const std::string& name);
	~RemotingTest() override;
	
	void testRegistration();
	void testPost();
	void testPut();
	void testGet();
	void testGetNotFound();
	void testCookie();
	void testFault();
	void testAliasOtherListener();
	void testAliasOnTwoListeners();
	void testAliasOnTwoListenersUnregisterFirst();
	void testAliasSameObjectTwoListeners();
	void testAliasRemovedWithListener();

	void setUp() override;
	void tearDown() override;

protected:
	virtual ITester::Ptr createProxy(const std::string& uri);

	void registerOtherListener();
		/// Registers a second Listener on a port of the loopback address.
		/// The port is kept for a later registration of another Listener.

	void registerOtherObject();
		/// Registers an object with the alias of the first Listener's object
		/// with the second Listener.

	void assertNotFound(ITester::Ptr pTester);
		/// Fails unless a request through the given proxy gives 404.

protected:
	std::string _listener;
	std::string _objectURI;
	std::string _publicURI;
	Poco::RemotingNG::REST::Listener::Ptr _pListener;
	Poco::Net::ServerSocket _otherSocket;
	std::string _otherEndPoint;
	std::string _otherPublicURI;
	std::string _otherListener;
	std::string _otherObjectURI;
};


class RemotingTestREST: public RemotingTest
{
public:
	explicit RemotingTestREST(const std::string& name);
	~RemotingTestREST() override;

	void setUp() override;

	static CppUnit::Test* suite();
};


class RemotingTestRESTCompressed: public RemotingTest
{
public:
	explicit RemotingTestRESTCompressed(const std::string& name);
	~RemotingTestRESTCompressed() override;

	void setUp() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestRESTChunked: public RemotingTest
{
public:
	explicit RemotingTestRESTChunked(const std::string& name);
	~RemotingTestRESTChunked() override;

	void setUp() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestRESTChunkedCompressed: public RemotingTest
{
public:
	explicit RemotingTestRESTChunkedCompressed(const std::string& name);
	~RemotingTestRESTChunkedCompressed() override;

	void setUp() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestRESTAuth: public RemotingTest
{
public:
	explicit RemotingTestRESTAuth(const std::string& name);
	~RemotingTestRESTAuth() override;

	void setUp() override;
	void tearDown() override;

	void testUnauthorized();
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
	ITester::Ptr createUnauthorizedProxy(const std::string& uri);
	
private:
	Poco::SharedPtr<Poco::Net::HTTPServer> _pHTTPServer;
};


class RemotingTestAuth: public CppUnit::TestCase
{
public:
	explicit RemotingTestAuth(const std::string& name);
	~RemotingTestAuth() override;
	
	void testAuthenticatedGoodCredentials();
	void testAuthenticatedNoCredentials();
	void testAuthenticatedBadCredentials();
	void testAuthenticatedGoodOAuthCredentials();
	void testAuthenticatedBadOAuthCredentials();
	void testPermission();
	void testNoPermission();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

protected:
	IAuthTester::Ptr createProxy(const std::string& uri);

protected:
	std::string _listener;
	std::string _objectURI;
	std::string _publicURI;
	Poco::RemotingNG::REST::Listener::Ptr _pListener;
};


#endif // RemotingTest_INCLUDED
