//
// SocketStreamTest.h
//
// Definition of the SocketStreamTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SocketStreamTest_INCLUDED
#define SocketStreamTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class SocketStreamTest: public CppUnit::TestCase
{
public:
	SocketStreamTest(const std::string& name);
	~SocketStreamTest();

	void testStreamEcho();
	void testLargeStreamEcho();
	void testEOF();
	void testLargeBlockEcho();
#ifdef POCO_HAVE_SENDFILE
	void testSendFile();
#endif
	void testIncompatibleSocket();
	void testSocketReference();

	void setUp();
	void tearDown();

	static CppUnit::Test* suite();

private:
};


#endif // SocketStreamTest_INCLUDED
