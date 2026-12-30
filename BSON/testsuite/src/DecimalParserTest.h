//
// DecimalParserTest.h
//
// Definition of the DecimalParserTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DecimalParserTest_INCLUDED
#define DecimalParserTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class DecimalParserTest: public CppUnit::TestCase
{
public:
	DecimalParserTest() = delete;
	explicit DecimalParserTest(const std::string& name);
	~DecimalParserTest() override;

	void setUp() override;
	void tearDown() override;

	void testFiniteValues();
	void testSpecialValues();
	void testExponentLimits();
	void testClampedExponent();
	void testTrailingZerosRemoved();
	void testInexact();
	void testTooLarge();
	void testSyntaxErrors();

	static CppUnit::Test* suite();
};


#endif // DecimalParserTest_INCLUDED
