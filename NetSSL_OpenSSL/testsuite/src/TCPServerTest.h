//
// TCPServerTest.h
//
// Definition of the TCPServerTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TCPServerTest_INCLUDED
#define TCPServerTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class TCPServerTest: public CppUnit::TestCase
{
public:
	explicit TCPServerTest(const std::string& name);
	~TCPServerTest() override;

	void testOneConnection();
	void testTwoConnections();
	void testMultiConnections();
	void testReuseSocket();
	void testReuseSession();
	void testReuseSessionDefaultIdContext();
	void testReuseSessionTLS13();
	void testNoSessionTicketsTLS13();
	void testClientClosesWithoutReadingTLS13();
	void testShutdownWithoutDataTLS13();
	void testContextInvalidCertificateHandler();
	void testAddCertificateAuthority();
	void testConfigDefaultsToExtendedVerification();
	void testReactorConnectionReadsOnError();
	void testReactorInputTimeoutKeepsDecryptedData();
	void testReactorInputTimeoutEndsPartialRecord();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TCPServerTest_INCLUDED
