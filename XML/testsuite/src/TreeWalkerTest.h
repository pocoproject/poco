//
// TreeWalkerTest.h
//
// Definition of the TreeWalkerTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TreeWalkerTest_INCLUDED
#define TreeWalkerTest_INCLUDED


#include "Poco/XML/XML.h"
#include "CppUnit/TestCase.h"


class TreeWalkerTest: public CppUnit::TestCase
{
public:
	explicit TreeWalkerTest(const std::string& name);
	~TreeWalkerTest() override;

	void testShowAll();
	void testShowElements();
	void testFilter();
	void testShowNothing();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TreeWalkerTest_INCLUDED
