//
// HashSetTest.h
//
// Definition of the HashSetTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HashSetTest_INCLUDED
#define HashSetTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class HashSetTest: public CppUnit::TestCase
{
public:
	explicit HashSetTest(const std::string& name);
	~HashSetTest() override;

	void testInsert();
	void testErase();
	void testIterator();
	void testConstIterator();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HashSetTest_INCLUDED
