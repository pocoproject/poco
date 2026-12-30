//
// ValueTest.h
//
// Definition of the ValueTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ValueTest_INCLUDED
#define ValueTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class ValueTest: public CppUnit::TestCase
{
public:
	ValueTest() = delete;
	explicit ValueTest(const std::string& name);
	~ValueTest() override;

	void setUp() override;
	void tearDown() override;

	void testObjectIdFromString();
	void testObjectIdInvalidString();
	void testObjectIdFromBytes();
	void testObjectIdTimestamp();
	void testObjectIdEquality();
	void testBinaryFromString();
	void testBinaryFromUUID();
	void testBinaryNotUUID();
	void testBinaryToStringHasNoLineBreaks();
	void testDecimal128FromString();
	void testDecimal128SpecialValues();
	void testDecimal128InvalidString();
	void testDecimal128ErrorMessages();
	void testDecimal128ExponentRange();
	void testDecimal128RoundTrip();
	void testRegularExpression();
	void testJavaScriptCode();
	void testSentinelsAndTimestamp();

	static CppUnit::Test* suite();
};


#endif // ValueTest_INCLUDED
