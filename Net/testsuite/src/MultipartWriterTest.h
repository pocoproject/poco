//
// MultipartWriterTest.h
//
// Definition of the MultipartWriterTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MultipartWriterTest_INCLUDED
#define MultipartWriterTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class MultipartWriterTest: public CppUnit::TestCase
{
public:
	explicit MultipartWriterTest(const std::string& name);
	~MultipartWriterTest() override;

	void testWriteOnePart();
	void testWriteTwoParts();
	void testBoundary();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MultipartWriterTest_INCLUDED
