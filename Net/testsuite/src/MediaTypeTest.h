//
// MediaTypeTest.h
//
// Definition of the MediaTypeTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MediaTypeTest_INCLUDED
#define MediaTypeTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class MediaTypeTest: public CppUnit::TestCase
{
public:
	explicit MediaTypeTest(const std::string& name);
	~MediaTypeTest() override;

	void testParse();
	void testToString();
	void testToStringQuotedPair();
	void testMatch();
	void testMatchRange();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MediaTypeTest_INCLUDED
