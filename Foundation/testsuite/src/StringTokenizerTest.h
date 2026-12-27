//
// StringTokenizerTest.h
//
// Definition of the StringTokenizerTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef StringTokenizerTest_INCLUDED
#define StringTokenizerTest_INCLUDED

#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"

class StringTokenizerTest: public CppUnit::TestCase
{
public:
	explicit StringTokenizerTest(const std::string& name);
	~StringTokenizerTest() override;

	void testStringTokenizer();
	void testFind();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};

#endif // StringTokenizerTest_INCLUDED
