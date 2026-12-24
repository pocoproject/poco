//
// UUIDGeneratorTest.h
//
// Definition of the UUIDGeneratorTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef UUIDGeneratorTest_INCLUDED
#define UUIDGeneratorTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class UUIDGeneratorTest: public CppUnit::TestCase
{
public:
	explicit UUIDGeneratorTest(const std::string& name);
	~UUIDGeneratorTest() override;

	void testTimeBased();
	void testRandom();
	void testNameBased();
	void testV6();
	void testV7();
	void testV6Uniqueness();
	void testV7Uniqueness();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // UUIDGeneratorTest_INCLUDED
