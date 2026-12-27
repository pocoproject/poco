//
// TypeListTest.h
//
// Definition of the TypeListTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TypeListTest_INCLUDED
#define TypeListTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class TypeListTest: public CppUnit::TestCase
{
public:
	explicit TypeListTest(const std::string& name);
	~TypeListTest() override;

	void testTypeList();
	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TypeListTest_INCLUDED
