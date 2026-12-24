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
	explicit SocketStreamTest(const std::string& name);
	~SocketStreamTest() override;

	void testStreamEcho();
	void testLargeStreamEcho();
	void testEOF();
	void testLargeBlockEcho();
#ifdef POCO_HAVE_SENDFILE
	void testSendFile();
#endif
	void testIncompatibleSocket();
	void testSocketWithoutImpl();
	void testSocketReference();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // SocketStreamTest_INCLUDED
