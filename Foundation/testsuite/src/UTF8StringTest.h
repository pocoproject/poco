//
// UTF8StringTest.h
//
// Definition of the UTF8StringTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef UTF8StringTest_INCLUDED
#define UTF8StringTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class UTF8StringTest: public CppUnit::TestCase
{
public:
	UTF8StringTest(const std::string& name);
	~UTF8StringTest() override;

	void testCompare();
	void testTransform();
	void testInvalidSequence();
	void testIsValid();
	void testIsValidMalformed();
	void testIsValidStringView();

	void testEscape();
	void testUnescape();
	void testUnescapeTrailingBackslash();

	void testNormalize();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // UTF8StringTest_INCLUDED
