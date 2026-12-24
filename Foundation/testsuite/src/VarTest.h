//
// VarTest.h
//
// Tests for Any types
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef VarTest_INCLUDED
#define VarTest_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "CppUnit/TestCase.h"
#include <string>
#include <typeinfo>
#include <utility>


POCO_CHECK_MINMAX_MACROS


class VarTest: public CppUnit::TestCase
{
public:
	explicit VarTest(const std::string& name);
	~VarTest() override;

	void testUDT();
	void testCtor();
	void testDate();
	void testUUID();
	void testEmpty();
	void testSharedPtr();
	void testVarVisitor();
	void testAssignFromOwnContent();
	void testEmplace();
	void testEmplaceTypes();
	void testExtractMutable();
	void testSwap();
	void testOverAlignedValue();
	void testFailedCopyLeavesTargetEmpty();
	void testFailedCopyKeepsTargetValue();
	void testFailedStructCopyAssignment();
	void testLocalStorage();
	void testCopyOnlyValue();
	void testMoveUsesNothrowCopy();
	void testThrowingHolderConstructorIsNotLocal();
	void testDefaultMoveToOfLocalHolder();
	void testCopyAssignmentPaths();
	void testPlaceholderMarks();
	void testPlaceholderLeafNeedsHolderGuarantee();
	void testAssignFromVarOwnedByHolder();
	void testPlaceholderFailedEmplaceLeavesItEmpty();
	void testDerivedHolderIsDestroyed();
	void testContentIsDestroyed();
	void testStringAssignmentKeepsBuffer();
	void testConvertibleRvalueUsesConversion();
	void testMoveDoesNotCopy();
	void testMoveKeepsValue();
	void testStorageSize();
	void testExtractPredefinedTypes();
	void testExtractRejectsSimilarTypes();
	void testExtractTypeWithoutTypeId();
	void testExtractIf();
	void testDerivedHolderHasNoTypeId();
	void testPlaceholderTypeId();
	void testTypeIdsAreDistinct();
	void testTypeIdValues();
	void testTypeIdsAreAssignedByPoco();
	void testHoldersWithTypeIdAreLocal();
	void testHolderStorageByMoveTo();
	void testDerivedHolderDoesNotInheritTypeId();
	void testNumberWithoutTypeId();
	void testDeclaredTypeIdIsIgnored();
	void testHolderDerivedFromStringHolder();
	void testHolderDerivedFromIntHolderIsMoved();
	void testHolderDerivedFromStringHolderIsCopyAssigned();
	void testCharPointerIsStoredAsString();
	void testStringViewIsStoredAsString();
	void testNullCharPointerThrows();
	void testAssignEmptyBracesEmpties();
	void testVisitorAcceptsAnyInvocable();
	void testVisitorRejectsNullHandler();
	void testVisitorRejectsMoveOnlyHandler();
	void testContainerAssignmentKeepsStorage();
	void testContainerAssignmentFromOwnContent();
	void testContainerAssignmentWithForeignHolder();
	void testSequenceAssignment();
	void testHolderWithForeignTypeIsNotExtracted();
	void testQueriesDoNotThrow();
	void testIsString();
	void testHolderConstructorsAreExplicit();
	void testPairAndStructConversions();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();

private:
	template <typename T>
	void checkMoveKeepsValue(const T& value)
	{
		Poco::Dynamic::Var source = value;
		Poco::Dynamic::Var target(std::move(source));
		assertTrue (source.isEmpty());
		assertTrue (isSameValue(target, value));

		Poco::Dynamic::Var assigned = 1;
		assigned = std::move(target);
		assertTrue (target.isEmpty());
		assertTrue (isSameValue(assigned, value));
	}

	template <typename T>
	[[nodiscard]] static bool isSameValue(const Poco::Dynamic::Var& var, const T& value)
	{
		if (var.type() != typeid(T)) return false;
		if constexpr (std::equality_comparable<T>)
			return var.extract<T>() == value;
		else
			return var.convert<std::string>() == Poco::Dynamic::Var(value).convert<std::string>();
	}

	template <typename T>
	void checkExtractAndConvert(const T& value)
	{
		const Poco::Dynamic::Var var = value;
		assertTrue (var.extract<T>() == value);
		assertTrue (var.convert<T>() == value);
	}

	template <typename S>
	void checkSequenceAssignment()
	{
		const S longer{1, std::string(100, 'x'), 3};
		const S shorter{4};

		Poco::Dynamic::Var var = shorter;
		var = longer;
		assertTrue (var.extract<S>() == longer);
		var = shorter;
		assertTrue (var.extract<S>() == shorter);

		const Poco::Dynamic::Var longerVar = longer;
		const Poco::Dynamic::Var shorterVar = shorter;
		var = longerVar;
		assertTrue (var.extract<S>() == longer);
		var = shorterVar;
		assertTrue (var.extract<S>() == shorter);
	}

	template <typename T>
	void checkExtractFails(const Poco::Dynamic::Var& var)
	{
		try
		{
			static_cast<void>(var.extract<T>());
			fail ("extract of a different type must throw");
		}
		catch (Poco::BadCastException&)
		{
		}
	}

	template <typename T>
	void testEmptyComparisons()
	{
		Poco::Dynamic::Var da;
		T val = 0;

		assertTrue (da != val);
		assertTrue (val != da);
		assertTrue (!(val == da));
		assertTrue (!(da == val));
		assertTrue (!(da < val));
		assertTrue (!(val < da));
		assertTrue (!(da > val));
		assertTrue (!(val > da));
		assertTrue (!(da <= val));
		assertTrue (!(val <= da));
		assertTrue (!(da >= val));
		assertTrue (!(val >= da));
	}
};


#endif // VarTest_INCLUDED
