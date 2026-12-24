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
#include "Poco/RemotingNG/HTTP/Listener.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/SharedPtr.h"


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
	void testCredentialsKeepAttributes();
	void testCredentialsWithoutUsernameAndPassword();
	void testAuthenticatedBadCredentials();
	void testPermission();
	void testNoPermission();
	void testPercentEncodedObjectPath();

	void setUp() override;
	void tearDown() override;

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

protected:
	std::string _listener;
	std::string _objectURI;
	Poco::RemotingNG::HTTP::Listener::Ptr _pListener;
};


class RemotingTestHTTP: public RemotingTest
{
public:
	explicit RemotingTestHTTP(const std::string& name);
	~RemotingTestHTTP() override;

	void setUp() override;

	static CppUnit::Test* suite();
};


class RemotingTestHTTPCompressed: public RemotingTest
{
public:
	explicit RemotingTestHTTPCompressed(const std::string& name);
	~RemotingTestHTTPCompressed() override;

	void setUp() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestHTTPNonChunked: public RemotingTest
{
public:
	explicit RemotingTestHTTPNonChunked(const std::string& name);
	~RemotingTestHTTPNonChunked() override;

	void setUp() override;

	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestHTTPAuth: public RemotingTest
{
public:
	explicit RemotingTestHTTPAuth(const std::string& name);
	~RemotingTestHTTPAuth() override;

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


class RemotingTestHTTPAuthChunked: public RemotingTestHTTPAuth
{
public:
	explicit RemotingTestHTTPAuthChunked(const std::string& name);
	~RemotingTestHTTPAuthChunked() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


#endif // RemotingTest_INCLUDED
