//
// StreamCopierTest.h
//
// Definition of the StreamCopierTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StreamCopierTest_INCLUDED
#define StreamCopierTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class StreamCopierTest: public CppUnit::TestCase
{
public:
	explicit StreamCopierTest(const std::string& name);
	~StreamCopierTest() override;

	void testBufferedCopy();
	void testBufferedCopyN();
	void testUnbufferedCopy();
	void testCopyToString();
	void testBufferedCopyRange();
	void testUnbufferedCopyRange();
#if defined(POCO_HAVE_INT64)
	void testBufferedCopy64();
	void testBufferedCopyN64();
	void testUnbufferedCopy64();
	void testCopyToString64();
	void testBufferedCopyRange64();
	void testUnbufferedCopyRange64();
#endif

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // StreamCopierTest_INCLUDED
