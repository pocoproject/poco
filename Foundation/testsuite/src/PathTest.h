//
// PathTest.h
//
// Definition of the PathTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PathTest_INCLUDED
#define PathTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class PathTest: public CppUnit::TestCase
{
public:
	explicit PathTest(const std::string& name);
	~PathTest() override;

	void testParseUnix1();
	void testParseUnix2();
	void testParseUnix3();
	void testParseUnix4();
	void testParseUnix5();
	void testParseWindows1();
	void testParseWindows2();
	void testParseWindows3();
	void testParseWindows4();
	void testParseWindows5();
	void testParseWindowsSlashBeforeDrive();
	void testParseVMS1();
	void testParseVMS2();
	void testParseVMS3();
	void testParseVMS4();
	void testParseGuess();
	void testTryParse();
	void testStatics();
	void testBaseNameExt();
	void testAbsolute();
	void testRobustness();
	void testParent();
	void testForDirectory();
	void testAddDirectorySeparator();
	void testExpand();
#if defined(POCO_OS_FAMILY_UNIX)
	void testExpandEscapedDollar();
	void testExpandKeepsBackslash();
	void testExpandCollapsesSlashes();
#endif
	void testHomeWithoutHomeEnv();
	void testListRoots();
	void testFind();
	void testSwap();
	void testResolve();
	void testPushPop();
	void testWindowsSystem();
	void testSelf();
	void testRejectEmbeddedNul();
	void testConversions();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // PathTest_INCLUDED
