//
// RegularExpressionTest.h
//
// Definition of the RegularExpressionTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RegularExpressionTest_INCLUDED
#define RegularExpressionTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class RegularExpressionTest: public CppUnit::TestCase
{
public:
	explicit RegularExpressionTest(const std::string& name);
	~RegularExpressionTest() override;

	void testIndex();
	void testMatch1();
	void testMatch2();
	void testMatch3();
	void testMatch4();
	void testMatch5();
	void testMatch6();
	void testMatchDateTime();
	void testExtract();
	void testSplit1();
	void testSplit2();
	void testSubst1();
	void testSubst2();
	void testSubst3();
	void testSubst4();
	void testSubst5();
	void testDefaultNewline();
	void testStaticMatchOptions();
	void testSubstEmptyMatch();
	void testSubstSearchesUnchangedSubject();
	void testSubstUnsetGroup();
	void testSubstOffset();
	void testSubstManyMatches();
	void testSubstSplitCharacter();
	void testSubstOne();
	void testSubstAnchored();
	void testError();
	void testGroup();
	void testMatchCaptureGroupCount();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // RegularExpressionTest_INCLUDED
