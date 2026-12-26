//
// ByteOrderTest.h
//
// Definition of the ByteOrderTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ByteOrderTest_INCLUDED
#define ByteOrderTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ByteOrderTest: public CppUnit::TestCase
{
public:
	explicit ByteOrderTest(const std::string& name);
	~ByteOrderTest() override;

	void testByteOrderFlip();
	void testByteOrderBigEndian();
	void testByteOrderLittleEndian();
	void testByteOrderNetwork();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ByteOrderTest_INCLUDED
