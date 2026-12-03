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
	VarOperatorTest(const std::string& name);
	~VarOperatorTest();

	void testComparisonOperators();
	void testArithmeticOperators();
	void testOperatorReturnTypes();
	void testArithmeticTable();
	void testComparisonTable();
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
	void testCharIsACharacterInOperators();
	void testCompoundAssignmentKeepsType();

	void setUp();
	void tearDown();
	static CppUnit::Test* suite();
};


#endif // VarOperatorTest_INCLUDED
