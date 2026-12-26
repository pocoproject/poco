//
// AnyTest.h
//
// Tests for Any types
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef AnyTest_INCLUDED
#define AnyTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class AnyTest: public CppUnit::TestCase
{
public:
	class Dummy{};

	explicit AnyTest(const std::string& name);
	~AnyTest() override;

	void testAnyConvertingCtor();
	void testAnyDefaultCtor();
	void testAnyCopyCtor();
	void testAnyCopyAssign();
	void testAnyConvertingAssign();
	void testAnyBadCast();
	void testAnySwap();
	void testAnyEmptyCopy();
	void testAnyCastToReference();

	void testAnyPointer();
	void testNullPtrTypes();
	void testAnyInt();
	void testAnyComplexType();
	void testAnyVector();
	void testAnySelfMoveAssign();
	void testAnyMoveDoesNotCopy();
	void testAnyFromLvalueAndRvalue();
	void testAnyFailedCopyLeavesTargetEmpty();
	void testAnyFailedCopyKeepsTargetValue();
	void testAnyOverAlignedValue();
	void testAnyLocalStorage();
	void testAnyValuesWithTypeIdAreLocal();
	void testAnyCopyOnlyValue();
	void testAnyStringLiteral();
	void testAnyRejectsArrayAndFunction();
	void testAnyMoveUsesNothrowCopy();
	void testAnyFailedMoveKeepsTargetValue();
	void testAnyCopyAssignmentPaths();
	void testCopyAssignInContainer();
	void testAnyVolatileValue();

	void testPlaceholder();
	void testPlaceholderSwapValue();
	void testStringAssignmentKeepsBuffer();
	void testAnyStorageSize();
	void testAnyCastByTypeId();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();

private:
	int _dummy = 0;
	Dummy _dummyObject;
};


#endif // AnyTest_INCLUDED
