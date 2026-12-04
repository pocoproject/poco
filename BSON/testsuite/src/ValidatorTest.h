//
// ValidatorTest.h
//
// Definition of the ValidatorTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ValidatorTest_INCLUDED
#define ValidatorTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class ValidatorTest: public CppUnit::TestCase
{
public:
	ValidatorTest() = delete;
	explicit ValidatorTest(const std::string& name);
	~ValidatorTest() override;

	void setUp() override;
	void tearDown() override;

	void testEveryTypeAcceptedWithStrictOptions();
	void testEmptyNames();
	void testDollarNames();
	void testDotNames();
	void testBooleanByte();
	void testArrayIndexOrder();
	void testDepthLimit();
	void testStructureErrorsInNestedDocuments();
	void testUnsupportedTypeInNestedDocument();

	static CppUnit::Test* suite();
};


#endif // ValidatorTest_INCLUDED
