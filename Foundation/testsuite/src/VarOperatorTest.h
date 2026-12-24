//
// VarOperatorTest.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarOperatorTest
//
// Definition of the VarOperatorTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarOperatorTest_INCLUDED
#define VarOperatorTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <string>


class VarOperatorTest: public CppUnit::TestCase
{
public:
	explicit VarOperatorTest(const std::string& name);
	~VarOperatorTest() override;

	void testComparisonOperators();
	void testArithmeticOperators();
	void testOperatorReturnTypes();
	void testArithmeticTable();
	void testComparisonTable();
	void testComparisonWithValueTable();
	void testOperatorsWithBuiltinOperand();
	void testArithmeticOfMixedVars();
	void testIntegerArithmeticIsChecked();
	void testDivisionByZero();
	void testModuloOperator();
	void testIncrementAndDecrement();
	void testComparisonOrder();
	void testSortMixedValues();
	void testStandardComparators();
	void testNullptrIsNotAValue();
	void testNullCharPointerOperandThrows();
	void testCompareStringWithStringOperand();
	void testLogicalOperatorsConvertToBool();
	void testCompareWithEnumerator();
	void testArithmeticWithUnscopedEnumeration();
	void testArithmeticWithScopedEnumeration();
	void testCharIsANumberInOperators();
	void testCompoundAssignmentAssignsResult();
	void testComparisonConvertsOtherOperand();
	void testOrderOfNumericStrings();
	void testOrderOfDecimalTexts();
	void testOrderOfKinds();
	void testOrderAsSetAndMapKey();
	void testOrderIsStrictWeakForRandomValues();
	void testStringOperandConcatenates();
	void testNumberParsesStringOperand();
	void testResultHasTypeOfCpp();
	void testIntegerResultHasExactValue();
	void testOtherValueOperand();
	void testArithmeticWithValueOperand();
	void testValueOperandNeedsConversionAndOperation();
	void testFloatComparesAsDoubleOfItsTextWithValue();
	void testOrderOfFloats();
	void testOrderOfTextsThatStartLikeNumbers();
	void testEqualityAgreesWithOrder();
	void testClearedAndMovedFromVarAreEmpty();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();
};


#endif // VarOperatorTest_INCLUDED
