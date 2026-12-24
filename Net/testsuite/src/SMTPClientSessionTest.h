//
// SMTPClientSessionTest.h
//
// Definition of the SMTPClientSessionTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SMTPClientSessionTest_INCLUDED
#define SMTPClientSessionTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class SMTPClientSessionTest: public CppUnit::TestCase
{
public:
	explicit SMTPClientSessionTest(const std::string& name);
	~SMTPClientSessionTest() override;

	void testLoginEHLO();
	void testLoginHELO();
	void testLoginFailed();
	void testLoginConnectedSocketWithHost();
	void testSend();
	void testSendMultiRecipient();
	void testMultiSeparateRecipient();
	void testSendFailed();
	void testSendInvalidHeader();
	void testSendInvalidNestedPartHeader();
	void testSendInvalidRecipient();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // SMTPClientSessionTest_INCLUDED
