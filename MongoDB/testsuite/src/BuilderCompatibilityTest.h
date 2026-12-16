//
// BuilderCompatibilityTest.h
//
// Definition of the BuilderCompatibilityTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BuilderCompatibilityTest_INCLUDED
#define BuilderCompatibilityTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <cstddef>


class BuilderCompatibilityTest: public CppUnit::TestCase
	/// Compares the bytes that Poco::BSON writes with those of Poco::MongoDB::Document.
{
public:
	BuilderCompatibilityTest() = delete;
	explicit BuilderCompatibilityTest(const std::string& name);
	~BuilderCompatibilityTest() override;

	void setUp() override;
	void tearDown() override;

	void testFindBodySameBytesAsDocument();
	void testUpdateStatementSameBytesAsDocument();
	void testAggregatePipelineSameBytesAsDocument();
	void testPipelinePieces();
	void testInsertObjectSameBytesAsDocument();
	void testCommonTypesSameBytesAsDocument();
	void testDeleteInThreeIdsSameBytesAsDocument();
	void testDeleteInThousandIdsSameBytesAsDocument();
	void testDeleteInThousandAndOneIdsSameBytesAsDocument();
	void testEveryValueTypeSameBytesAsDocument();
	void testWriteDocumentSameBytesAsDocument();
	void testFieldsSameBytesAsDocument();
	void testExtractReadsDocumentBytes();
	void testPlainValuesSameBytesAsDocument();
	void testStringEscapesSameBytesAsDocument();
	void testIntegersAndDoublesSameBytesAsDocument();
	void testObjectIdWrapperSameBytesAsDocument();
	void testDateWrapperSameBytesAsDocument();
	void testNumberIntAndNumberLongWrappersSameBytesAsDocument();
	void testNumberDoubleWrapperSameBytesAsDocument();
	void testNumberDecimalWrapperSameBytesAsDocument();
	void testBinaryWrapperSameBytesAsDocument();
	void testUuidWrapperSameBytesAsDocument();
	void testRegularExpressionWrapperSameBytesAsDocument();
	void testTimestampWrapperSameBytesAsDocument();
	void testMinKeyAndMaxKeyWrappersSameBytesAsDocument();
	void testCodeWrapperSameBytesAsDocument();
	void testWrappersInArraysAndNestedDocumentsSameBytesAsDocument();
	void testWrapperLookalikesSameBytesAsDocument();
	void testScalarPlaceholdersSameBytesAsDocument();
	void testContainerPlaceholdersSameBytesAsDocument();
	void testMemberPlaceholdersSameBytesAsDocument();

	static CppUnit::Test* suite();

private:
	void checkDeleteIn(std::size_t count);
		/// Compares the delete statement of count ids, written from a range and from an
		/// in-place callable, with the Document.
};


#endif // BuilderCompatibilityTest_INCLUDED
