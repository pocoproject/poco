//
// VarJSONTest.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarJSONTest
//
// Definition of the VarJSONTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarJSONTest_INCLUDED
#define VarJSONTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <string>


class VarJSONTest: public CppUnit::TestCase
{
public:
	explicit VarJSONTest(const std::string& name);
	~VarJSONTest() override;

	void testArrayToString();
	void testArrayToStringEscape();
	void testStructToString();
	void testOrderedStructToString();
	void testStructToStringEscape();
	void testArrayOfStructsToString();
	void testStructWithArraysToString();
	void testJSONDeserializeString();
	void testJSONDeserializePrimitives();
	void testJSONDeserializeArray();
	void testJSONDeserializeStruct();
	void testJSONRoundtripStruct();
	void testJSONDeserializeComplex();
	void testJSONDeserializeArrayWrongClose();
	void testJSONDeserializeMalformed();
	void testJSONDeserializeNestingLimit();
	void testJSONParseDecodesUnicodeEscapes();
	void testJSONParseRejectsMalformedText();
	void testJSONParseNumbers();
	void testParseNumberForms();
	void testJSONParseQuotesPartOfLongNumber();
	void testContainerToStringAssigns();
	void testJSONOutputOfUTF16String();
	void testJSONOutputOfNonFiniteNumbers();
	void testJSONRoundTripOfNestedValues();
	void testAppendJSON();
	void testJSONOutputOfChar();
	void testJSONOutputOfNegativeZero();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();
};


#endif // VarJSONTest_INCLUDED
