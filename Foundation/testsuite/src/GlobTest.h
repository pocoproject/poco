//
// GlobTest.h
//
// Definition of the GlobTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef GlobTest_INCLUDED
#define GlobTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <set>


class GlobTest: public CppUnit::TestCase
{
public:
	explicit GlobTest(const std::string& name);
	~GlobTest() override;

	void testMatchChars();
	void testMatchQM();
	void testMatchQMInvalidSequence();
	void testMatchAsterisk();
	void testMatchRange();
	void testMisc();
	void testGlob();
	void testCaseless();
	void testCaselessInvalidSequence();
	void testMatchEmptyPattern();
	void testMatchAsteriskBacktracking();
	void testMatchManyAsterisksInBoundedTime();
	void testMatchConst();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void createFile(const std::string& path);
	void translatePaths(std::set<std::string>& paths);
};


#endif // GlobTest_INCLUDED
