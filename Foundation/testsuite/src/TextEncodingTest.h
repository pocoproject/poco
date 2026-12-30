//
// TextEncodingTest.h
//
// Definition of the TextEncodingTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TextEncodingTest_INCLUDED
#define TextEncodingTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class TextEncodingTest: public CppUnit::TestCase
{
public:
	explicit TextEncodingTest(const std::string& name);
	~TextEncodingTest() override;

	void testTextEncoding();
	void testSequenceLengthUTF8();
	void testSequenceLengthUTF16();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TextEncodingTest_INCLUDED
