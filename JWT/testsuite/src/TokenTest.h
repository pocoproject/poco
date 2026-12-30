//
// TokenTest.h
//
// Definition of the TokenTest class.
//
// Copyright (c) 2019, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TokenTest_INCLUDED
#define TokenTest_INCLUDED


#include "Poco/JWT/JWT.h"
#include "CppUnit/TestCase.h"


class TokenTest: public CppUnit::TestCase
{
public:
	explicit TokenTest(const std::string& name);
	~TokenTest() override;

	void setUp() override;
	void tearDown() override;

	void testParse();
	void testParseNoSig();
	void testSerialize();
	void testAssign();
	void testAudience();
	void testMovedFrom();

	static CppUnit::Test* suite();
};


#endif // TokenTest_INCLUDED
