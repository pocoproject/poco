//
// TCPServerTest.h
//
// Definition of the TCPServerTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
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

	void testFactoryInClass();
	void testOneConnection();
	void testTwoConnections();
	void testMultiConnections();
	void testThreadCapacity();
	void testFilter();
	void testAcceptResourceError();
	void testConnectionCountAfterDestructor();
	void testFactoryThrows();
	void testRefusedNotCounted();
	void testDestroyRunningSubclass();
	void testNoDelay();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void checkPauseAfterAcceptError(int errorCode);
};


#endif // TCPServerTest_INCLUDED
