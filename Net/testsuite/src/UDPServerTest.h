//
// UDPServerTest.h
//
// Definition of the UDPServerTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef UDPServerTest_INCLUDED
#define UDPServerTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"
#include "Poco/Thread.h"

class UDPServerTest: public CppUnit::TestCase
{
public:
	explicit UDPServerTest(const std::string& name);
	~UDPServerTest() override;

	void testServer();
	void testRunningSubclass();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // UDPServerTest_INCLUDED
