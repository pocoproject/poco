//
// VarContainerTest.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarContainerTest
//
// Definition of the VarContainerTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarContainerTest_INCLUDED
#define VarContainerTest_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/VarIterator.h"
#include "CppUnit/TestCase.h"
#include <string>
#include <vector>


class VarContainerTest: public CppUnit::TestCase
{
public:
	explicit VarContainerTest(const std::string& name);
	~VarContainerTest() override;

	void testIsStruct();
	void testIsArray();
	void testArrayIdxOperator();
	void testDynamicPair();
	void testDynamicStructBasics();
	void testOrderedDynamicStructBasics();
	void testDynamicStructString();
	void testDynamicStructEmptyString();
	void testDynamicStructNoEscapeString();
	void testOrderedDynamicStructString();
	void testDynamicStructInt();
	void testOrderedDynamicStructInt();
	void testIterator();
	void testIteratorSwap();
	void testConstElementAccessDoesNotInsert();
	void testConstElementAccessFromThreads();
	void testStructIterationYieldsMembersInKeyOrder();
	void testIteratorArithmeticAtEnd();
	void testListIteratorMovesInBothDirections();
	void testIteratorIsRandomAccessRange();
	void testElementAccessOnNonContainerThrows();
	void testPairElementAccessByName();
	void testStructValueTypeIsContainerValueType();
	void testStructEraseReturnsNextIterator();
	void testIntStructLookupNamesKey();
	void testStructAtThrowsNamingKey();
	void testStructWithoutTransparentLookupInVar();
	void testStructHeterogeneousLookup();
	void testStructLookupByConvertibleName();
	void testIndexOutOfRangeNamesContainer();
	void testStructFromNameValuePairs();
	void testStructInsertMovesValue();
	void testStructTryEmplaceAndInsertOrAssign();
	void testStructEraseIf();
	void testPairToStringIsConst();
	void testStructAndPairCastMessages();
	void testIteratorMoveByLowestDifference();
	void testStructKeyAndValueViews();
	void testSequenceIteratorAccessesElementsInPlace();
	void testIteratorWithoutElementsOfVarThrows();
	void testIndexWithVarKey();
	void testContainerAssignment();
	void testStringIsNotIterable();
	void testIntStructKeyOutOfRange();
	void testStructFromMovedData();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();

private:
	template <typename S>
	void checkEraseReturnsNextIterator();
	template <typename S>
	void checkAtThrowsNamingKey();
	template <typename S>
	void checkHeterogeneousLookup();
	template <typename S>
	void checkLookupByConvertibleName();
	template <typename S>
	void checkConstructionFromPairs();
	template <typename S>
	void checkInsertMovesValue();
	template <typename S>
	void checkTryEmplaceAndInsertOrAssign();
	template <typename S>
	void checkEraseIf();
	template <typename C>
	void checkSequenceIterator();
	void testGetIdxMustThrow(Poco::Dynamic::Var& a1, std::vector<Poco::Dynamic::Var>::size_type n);
	template<typename T>
	void testGetIdx(const Poco::Dynamic::Var& a1, std::vector<Poco::Dynamic::Var>::size_type n, const T& expectedResult)
	{
		Poco::Dynamic::Var val1 = a1[n];
		assertTrue (val1 == expectedResult);

		const Poco::Dynamic::Var c1 = a1;
		assertTrue (a1 == c1); // silence the compiler
		const Poco::Dynamic::Var cval1 = a1[n];
		assertTrue (cval1 == expectedResult);
	}

	template <typename C>
	void testContainerIterator()
	{
		C cont;
		Poco::Dynamic::Var arr(cont);
		int counter = 0;

		// test empty
		assertTrue (arr.size() == 0);
		Poco::Dynamic::Var::Iterator it = arr.begin();
		Poco::Dynamic::Var::Iterator end = arr.end();

		for (; it != end; ++it)
		{
			*it = ++counter;
		}
		assertTrue(counter == 0);

		// test non-empty
		cont.push_back(1);
		cont.push_back("2");
		cont.push_back(3.5);
		arr = cont;
		assertTrue (arr.size() == 3);
		it = arr.begin();
		end = arr.end();
		counter = 0;
		for (; it != end; ++it)
		{
			switch (++counter)
			{
			case 1:
				assertTrue (*it == 1);
				break;
			case 2:
				assertTrue (*it == "2");
				break;
			case 3:
				assertTrue (*it == 3.5);
				break;
			default:
				fail ("must fail - wrong size");
			}
		}
	}
};


#endif // VarContainerTest_INCLUDED
