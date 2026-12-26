//
// LiteralTest.h
//
// Definition of the LiteralTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LiteralTest_INCLUDED
#define LiteralTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class LiteralTest: public CppUnit::TestCase
{
public:
	LiteralTest() = delete;
	explicit LiteralTest(const std::string& name);
	~LiteralTest() override;

	void setUp() override;
	void tearDown() override;

	void testConstantLiterals();
	void testScalarPlaceholders();
	void testPlaceholdersWithoutFixedType();
	void testContainerPlaceholders();
	void testLiteralsAsValues();
	void testOmittableValues();
	void testRenumberedArrays();
	void testLongArrays();
	void testMemberPlaceholders();
	void testLiteralsInCallables();
	void testFixedSizes();
	void testArguments();
	void testDepth();
	void testSelfWrites();
	void testStrongGuarantee();

	static CppUnit::Test* suite();
};


#endif // LiteralTest_INCLUDED
