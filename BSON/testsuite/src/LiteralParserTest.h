//
// LiteralParserTest.h
//
// Definition of the LiteralParserTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LiteralParserTest_INCLUDED
#define LiteralParserTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class LiteralParserTest: public CppUnit::TestCase
{
public:
	LiteralParserTest() = delete;
	explicit LiteralParserTest(const std::string& name);
	~LiteralParserTest() override;

	void setUp() override;
	void tearDown() override;

	void testValues();
	void testStrings();
	void testIntegers();
	void testDoubleBoundaries();
	void testRandomDoubles();
	void testRandomDigitStrings();
	void testDates();
	void testRandomDates();
	void testBase64();
	void testWrappers();
	void testOrdinaryDocuments();
	void testWrapperErrorOrder();
	void testDuplicateNames();
	void testPlaceholders();
	void testReadPatterns();
	void testDepth();
	void testErrorPositions();
	void testCapacities();

	static CppUnit::Test* suite();
};


#endif // LiteralParserTest_INCLUDED
