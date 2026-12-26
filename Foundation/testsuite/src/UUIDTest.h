//
// UUIDTest.h
//
// Definition of the UUIDTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef UUIDTest_INCLUDED
#define UUIDTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class UUIDTest: public CppUnit::TestCase
{
public:
	explicit UUIDTest(const std::string& name);
	~UUIDTest() override;

	void testParse();
	void testBuffer();
	void testCompare();
	void testVersion();
	void testVariant();
	void testSwap();
	void testTryParse();
	void testV6();
	void testV7();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // UUIDTest_INCLUDED
