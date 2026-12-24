//
// TextTest.h
//
// Definition of the TextTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TextTest_INCLUDED
#define TextTest_INCLUDED


#include "Poco/XML/XML.h"
#include "CppUnit/TestCase.h"


class TextTest: public CppUnit::TestCase
{
public:
	explicit TextTest(const std::string& name);
	~TextTest() override;

	void testLength();
	void testSubstring();
	void testAppend();
	void testInsert();
	void testDelete();
	void testReplace();
	void testSplit();
	void testSplitCDATA();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TextTest_INCLUDED
