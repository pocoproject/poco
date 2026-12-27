//
// SharedPtrTest.h
//
// Definition of the SharedPtrTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SharedPtrTest_INCLUDED
#define SharedPtrTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class SharedPtrTest: public CppUnit::TestCase
{
public:
	explicit SharedPtrTest(const std::string& name);
	~SharedPtrTest() override;

	void testSharedPtr();

	void testImplicitCast();
	void testExplicitCast();
	void testSelfMoveAssign();
	void testMoveAssignFromOwnedPointer();
	void testConvertsFromDerivedOnly();
	void testDerivedToBase();
	void testDerivedToSecondBase();
	void testOtherReleasePolicy();
	void testCastReferenceCount();
	void testForwardDeclared();
	void testConvertsToBoolOnlyExplicitly();
	void testRejectsAutoPtr();
	void testComparisonOperands();
	void testOrderedSetLookup();
	void testArrayAccess();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // SharedPtrTest_INCLUDED
