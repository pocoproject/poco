//
// GenUtilityTest.h
//
// Definition of the GenUtilityTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef GenUtilityTest_INCLUDED
#define GenUtilityTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class GenUtilityTest: public CppUnit::TestCase
{
public:
	GenUtilityTest() = delete;
	explicit GenUtilityTest(const std::string& name);
	~GenUtilityTest() override;

	void testIsPtrType();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // GenUtilityTest_INCLUDED
