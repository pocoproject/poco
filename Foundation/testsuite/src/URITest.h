//
// URITest.h
//
// Definition of the URITest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef URITest_INCLUDED
#define URITest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class URITest: public CppUnit::TestCase
{
public:
	explicit URITest(const std::string& name);
	~URITest() override;

	void testConstruction();
	void testParse();
	void testToString();
	void testCompare();
	void testNormalize();
	void testResolve();
	void testSwap();
	void testEncodeDecode();
	void testOther();
	void testFromPath();
	void testQueryParameters();
	void testQueryParametersPlus();
	void testControlCharacters();
	void testUserInfo();
	void testToStringWithoutUserInfo();
	void testRawPath();
	void testSetRawPath();
	void testRawPathCopyMoveSwap();
	void testResolveRawPath();
	void testNormalizeRawPath();
	void testCompareRawPath();
	void testPortSyntax();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // URITest_INCLUDED
