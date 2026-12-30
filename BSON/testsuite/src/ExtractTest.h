//
// ExtractTest.h
//
// Definition of the ExtractTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ExtractTest_INCLUDED
#define ExtractTest_INCLUDED


#include "Poco/BSON/BSON.h"
#include "CppUnit/TestCase.h"


class ExtractTest: public CppUnit::TestCase
{
public:
	ExtractTest() = delete;
	explicit ExtractTest(const std::string& name);
	~ExtractTest() override;

	void setUp() override;
	void tearDown() override;

	void testScalarTargets();
	void testIntegerTargets();
	void testFloatingPointTargets();
	void testByteContainers();
	void testTimePoints();
	void testTimePointOutOfRangeThrows();
	void testMissingMembers();
	void testNullMembers();
	void testWrongTypeMembers();
	void testOptionalTargets();
	void testGroups();
	void testGroupsNotDocuments();
	void testOptionalGroup();
	void testOptionalGroupNotDocument();
	void testOptionalGroupLevels();
	void testRequiredGroupsWithOptionalTargets();
	void testManyTargets();
	void testManyTargetsInOnePass();
	void testPatternReused();
	void testVectors();
	void testFields();
	void testRecursiveFields();
	void testRoundTrip();
	void testMemberTargets();
	void testFirstMemberWins();
	void testNestingDepth();
	void testEarlyExit();
	void testTargetsBeforeExceptionKeepValues();
	void testViewsReferToDocument();

	static CppUnit::Test* suite();
};


#endif // ExtractTest_INCLUDED
