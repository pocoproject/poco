//
// BuilderTest.h
//
// Definition of the BuilderTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BuilderTest_INCLUDED
#define BuilderTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class BuilderTest: public CppUnit::TestCase
{
public:
	BuilderTest() = delete;
	explicit BuilderTest(const std::string& name);
	~BuilderTest() override;

	void setUp() override;
	void tearDown() override;

	void testScalarValues();
	void testIntegerWidths();
	void testUnsignedAboveInt64Throws();
	void testCharArrays();
	void testByteRangesAsBinary();
	void testVectorOfBool();
	void testNullStringPointerThrows();
	void testRunTimeNames();
	void testTimePointOutOfRangeThrows();
	void testWhen();
	void testLazyWhenCalledOnlyIfTrue();
	void testOptional();
	void testVariant();
	void testPairRanges();
	void testRangesAndViews();
	void testArrayOf();
	void testFixedSizeArrayReservesItsBytes();
	void testViewsAsValues();
	void testInPlaceCallables();
	void testLiteralsAsValues();
	void testLiteralsInArrays();
	void testExtendSources();
	void testExtendFiltered();
	void testOmittableSources();
	void testValueBodies();
	void testArrayExtendRenames();
	void testPrecedence();
	void testRecursiveFields();
	void testConverterForms();
	void testConverterWriteErrors();
	void testDepthOfViews();
	void testDepthOfExtend();
	void testDepthOfCallables();
	void testDepthOfConverterWrite();
	void testDepthOfRecursiveFields();
	void testViewIntoOpenDocumentRefused();
	void testSelfWriteThroughCallable();
	void testViewOfMemberAllowed();
	void testSubBuilderReentry();
	void testSubBuilderSameLevelReentry();
	void testViewChangedRefused();
	void testStrongGuarantee();
	void testStrongGuaranteeOfSubBuilders();
	void testWriteDocument();
	void testWriteDocumentNestedThrows();
	void testWriteDocumentSources();

	static CppUnit::Test* suite();
};


#endif // BuilderTest_INCLUDED
