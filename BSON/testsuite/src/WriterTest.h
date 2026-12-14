//
// WriterTest.h
//
// Definition of the WriterTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef WriterTest_INCLUDED
#define WriterTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class WriterTest: public CppUnit::TestCase
{
public:
	WriterTest() = delete;
	explicit WriterTest(const std::string& name);
	~WriterTest() override;

	void setUp() override;
	void tearDown() override;

	void testFixedSizeValues();
	void testDateTimeTruncatesTowardZero();
	void testStringValues();
	void testRegularExpressionOptionsSorted();
	void testBinaryValues();
	void testOldBinaryRoundTrip();
	void testNestedDocumentsAndArrays();
	void testCopiedDocumentsAndElements();
	void testGrowthKeepsContent();
	void testAppendFromOwnBytesWhileGrowing();
	void testMoveConstructionFromInline();
	void testMoveConstructionFromHeap();
	void testMoveAssignment();
	void testClearKeepsCapacity();
	void testReserve();
	void testArrayIndexNames();
	void testNullCharacterLeavesSizeUnchanged();
	void testTimestampOutOfRangeLeavesSizeUnchanged();

	static CppUnit::Test* suite();
};


#endif // WriterTest_INCLUDED
