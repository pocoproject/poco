//
// SocketConnectorTest.h
//
// Definition of the SocketConnectorTest class.
//
// Copyright (c) 2005-2019, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SocketConnectorTest_INCLUDED
#define SocketConnectorTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class SocketConnectorTest: public CppUnit::TestCase
{
public:
	explicit SocketConnectorTest(const std::string& name);
	~SocketConnectorTest() override;

	void testUnregisterConnector();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // SocketConnectorTest_INCLUDED
