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
#include "Poco/RemotingNG/JSONRPC/Listener.h"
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
	void testCookie();
	void testAuthenticatedGoodCredentials();
	void testAuthenticatedNoCredentials();
	void testCredentialsKeepAttributes();
	void testCredentialsWithoutUsernameAndPassword();
	void testAuthenticatedBadCredentials();
	void testPermission();
	void testNoPermission();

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
	Poco::RemotingNG::JSONRPC::Listener::Ptr _pListener;
};


class RemotingTestJSONRPC: public RemotingTest
{
public:
	explicit RemotingTestJSONRPC(const std::string& name);
	~RemotingTestJSONRPC() override;

	void setUp() override;

	static CppUnit::Test* suite();
};


class RemotingTestJSONRPCCompressed: public RemotingTest
{
public:
	explicit RemotingTestJSONRPCCompressed(const std::string& name);
	~RemotingTestJSONRPCCompressed() override;

	void setUp() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestJSONRPCNonChunked: public RemotingTest
{
public:
	explicit RemotingTestJSONRPCNonChunked(const std::string& name);
	~RemotingTestJSONRPCNonChunked() override;

	void setUp() override;

	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


class RemotingTestJSONRPCAuth: public RemotingTest
{
public:
	explicit RemotingTestJSONRPCAuth(const std::string& name);
	~RemotingTestJSONRPCAuth() override;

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


class RemotingTestJSONRPCAuthChunked: public RemotingTestJSONRPCAuth
{
public:
	explicit RemotingTestJSONRPCAuthChunked(const std::string& name);
	~RemotingTestJSONRPCAuthChunked() override;
	
	static CppUnit::Test* suite();

protected:
	ITester::Ptr createProxy(const std::string& uri) override;
};


#endif // RemotingTest_INCLUDED
