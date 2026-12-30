//
// MultipartReaderTest.h
//
// Definition of the MultipartReaderTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MultipartReaderTest_INCLUDED
#define MultipartReaderTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class MultipartReaderTest: public CppUnit::TestCase
{
public:
	explicit MultipartReaderTest(const std::string& name);
	~MultipartReaderTest() override;

	void testReadOnePart();
	void testReadTwoParts();
	void testReadEmptyLines();
	void testReadLongPart();
	void testGuessBoundary();
	void testPreamble();
	void testBadBoundary();
	void testEmptyBoundary();
	void testRobustness();
	void testUnixLineEnds();
	void testBoundaryAtWindowEnd();
	void testDelimiterLookalikes();
	void testGuessBoundaryEmptyArgument();
	void testPartContentLengthLargerThanBody();
	void testPartContentLengthZero();
	void testPartContentLengthSmallerThanBody();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MultipartReaderTest_INCLUDED
