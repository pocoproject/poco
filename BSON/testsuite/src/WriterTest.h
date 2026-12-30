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
	void testGrowthLeavesRoomForTerminator();
	void testAppendFromOwnBytesWhileGrowing();
	void testMoveConstructionFromInline();
	void testMoveConstructionFromHeap();
	void testMoveAssignment();
	void testClearKeepsCapacity();
	void testReserve();
	void testTruncateKeepsCapacity();
	void testTruncateBeyondSizeAsserts();
	void testArrayIndexNames();
	void testArrayIndexElementName();
	void testElementNameSources();
	void testElementNameNullPointer();
	void testNullCharacterLeavesSizeUnchanged();
	void testTimestampOutOfRangeLeavesSizeUnchanged();
	void testOperationRunsOnce();
	void testOperationKeepsStartBuffer();
	void testOperationKeepsSourceOfGrowingAppend();
	void testOperationLimitsTruncate();
	void testElementHeader();
	void testElementsMatchPublicAppends();
	void testBodiesMatchPublicAppends();
	void testStringBody();
	void testStringBodyTooLarge();

	static CppUnit::Test* suite();
};


#endif // WriterTest_INCLUDED
