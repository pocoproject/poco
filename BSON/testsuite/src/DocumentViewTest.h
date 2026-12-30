//
// DocumentViewTest.h
//
// Definition of the DocumentViewTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DocumentViewTest_INCLUDED
#define DocumentViewTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class DocumentViewTest: public CppUnit::TestCase
{
public:
	DocumentViewTest() = delete;
	explicit DocumentViewTest(const std::string& name);
	~DocumentViewTest() override;

	void setUp() override;
	void tearDown() override;

	void testExtractEveryType();
	void testParseEveryType();
	void testHandlerReturnsReference();
	void testFindBeforeMalformedElement();
	void testFind();
	void testForEachOrder();
	void testForEachKeepsTheViewItStarted();
	void testForEachPassesConstElement();
	void testForEachStopsWhenVisitReturnsFalse();
	void testCountAndEmpty();
	void testEquality();
	void testNestedDocumentsAndArrays();
	void testTrailingBytesAllowed();
	void testFewerThanFiveBytesAvailable();
	void testSizeFieldTooSmall();
	void testSizeFieldNegative();
	void testSizeFieldLargerThanAvailable();
	void testMissingTerminator();
	void testElementTypeZeroBeforeEnd();
	void testElementNameNotTerminated();
	void testStringLengthZero();
	void testStringLengthNegative();
	void testStringPastEnd();
	void testStringNotTerminated();
	void testBinaryLengthNegative();
	void testBinaryPastEnd();
	void testOldBinaryInnerLength();
	void testNestedDocumentPastParent();
	void testRegexPatternNotTerminated();
	void testRegexOptionsNotTerminated();
	void testFixedSizeValuesCutOff();
	void testUnsupportedTypes();
	void testDepthLimit();
	void testBadCast();
	void testBoolOtherThanZeroIsTrue();
	void testUUIDSubtypeAndSize();
	void testDateTimeClamped();
	void testTruncatedDocuments();
	void testIsTypeAgreesWithExtract();
	void testExistsGetAndIsType();
	void testGetReturnsFirstElementOfName();
	void testConvertIntegerToInteger();
	void testConvertDoubleToInteger();
	void testConvertToFloatingPoint();
	void testConvertOtherTypes();
	void testIteratorsVisitEveryElement();
	void testIteratorsWithRangeAlgorithms();
	void testIteratorsAreMultipass();
	void testIteratorsOfEmptyDocument();
	void testIteratorThrowsAtMalformedElement();
	void testIteratorsOutliveTheView();
	void testArrayViewCountAndEmpty();
	void testArrayViewFindByPosition();
	void testArrayViewPositionIsOrderNotName();
	void testArrayViewGetAndIsType();
	void testArrayViewForEachOrder();
	void testArrayViewForEachStopsWhenVisitReturnsFalse();
	void testArrayViewEquality();
	void testExtractArrayView();
	void testAppendArrayRoundTrip();
	void testArrayViewIterators();
	void testArrayViewFindBeforeMalformedElement();
	void testValueTraitsRoundTrip();

	static CppUnit::Test* suite();
};


#endif // DocumentViewTest_INCLUDED
