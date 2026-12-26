//
// AutoPtrTest.h
//
// Definition of the AutoPtrTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AutoPtrTest_INCLUDED
#define AutoPtrTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class AutoPtrTest: public CppUnit::TestCase
{
public:
	explicit AutoPtrTest(const std::string& name);
	~AutoPtrTest() override;

	void testAutoPtr();
	void testOps();
	void testMakeAuto();
	void testSelfMoveAssign();
	void testMoveAssignFromOwnedPointer();
	void testConvertsFromDerivedOnly();
	void testDerivedToBase();
	void testDerivedToSecondBase();
	void testCast();
	void testForwardDeclared();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // AutoPtrTest_INCLUDED
