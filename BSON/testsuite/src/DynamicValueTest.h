//
// DynamicValueTest.h
//
// Definition of the DynamicValueTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DynamicValueTest_INCLUDED
#define DynamicValueTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class DynamicValueTest: public CppUnit::TestCase
{
public:
	DynamicValueTest() = delete;
	explicit DynamicValueTest(const std::string& name);
	~DynamicValueTest() override;

	void setUp() override;
	void tearDown() override;

	void testEmptyVarWritesNull();
	void testIntegersWriteByWidth();
	void testScalarsWriteAsNative();
	void testValueClassesWriteAsNative();
	void testComparisonWithValueClass();
	void testValueClassesConvertToExtendedJSON();
	void testValueClassStorage();
	void testStructsWriteAsDocuments();
	void testSequencesWriteAsArrays();
	void testUnwrittenTypesThrow();
	void testMemberOrder();
	void testVarsInBuilderEntryPoints();
	void testNestingDepth();
	void testWriterUnchangedAfterException();
	void testDecodeTypes();
	void testDecodeDuplicateNames();
	void testDecodeKeepsExistingMembers();
	void testTargetAfterDecodeFailure();
	void testCanonicalRoundTrip();
	void testNonCanonicalInputIdempotent();
	void testDecodedDocumentToString();
	void testDecodeClampsDateTimeToVarRange();

	static CppUnit::Test* suite();
};


#endif // DynamicValueTest_INCLUDED
