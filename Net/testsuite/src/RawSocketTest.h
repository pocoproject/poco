//
// RawSocketTest.h
//
// Definition of the RawSocketTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RawSocketTest_INCLUDED
#define RawSocketTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class RawSocketTest: public CppUnit::TestCase
{
public:
	explicit RawSocketTest(const std::string& name);
	~RawSocketTest() override;

	void testEchoIPv4();
	void testSendToReceiveFromIPv4();
	void testEchoIPv4Move();
	void testMove();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	static bool rawSocketsAvailable();
		/// Raw sockets need elevated privileges on most platforms; returns
		/// false when they cannot be created, so the tests skip instead of
		/// reporting an environment limitation as a failure.

	static bool _probed;
	static bool _available;
};


#endif // RawSocketTest_INCLUDED
