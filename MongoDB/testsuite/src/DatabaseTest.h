//
// DatabaseTest.h
//
// Definition of the DatabaseTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DatabaseTest_INCLUDED
#define DatabaseTest_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "CppUnit/TestCase.h"


class DatabaseTest: public CppUnit::TestCase
	/// Tests of Database against the in-process MongoDBTestServer, whose SCRAM
	/// server-first-message is built per request.
{
public:
	explicit DatabaseTest(const std::string& name);
	~DatabaseTest() override;

	void testSCRAMRefusesLowIterationCount();
	void testSCRAMRefusesForeignServerNonce();
	void testSCRAMAcceptsMinimumIterationCount();
	void testAuthenticateEscapesUserName();
	void testAuthenticateErrorReplies();
	void testAuthenticateNegotiatesMechanism();
	void testAuthenticateHelloErrorReply();
	void testAuthenticateNonASCIIPassword();
	void testConnectURIAuthenticates();
	void testConnectURIAuthenticationDatabase();
	void testConnectURIFailedAuthenticationDisconnects();
	void testCreateIndexSendsVersionAsV();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // DatabaseTest_INCLUDED
