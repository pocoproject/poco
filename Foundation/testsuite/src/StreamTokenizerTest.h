//
// StreamTokenizerTest.h
//
// Definition of the StreamTokenizerTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StreamTokenizerTest_INCLUDED
#define StreamTokenizerTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class StreamTokenizerTest: public CppUnit::TestCase
{
public:
	explicit StreamTokenizerTest(const std::string& name);
	~StreamTokenizerTest() override;

	void testTokenizer1();
	void testTokenizer2();
	void testTokenizer3();
	void testTokenizer4();
	void testTokenizer5();
	void testTokenizer6();
	void testTokenizer7();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // StreamTokenizerTest_INCLUDED
