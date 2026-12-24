//
// RandomStreamTest.h
//
// Definition of the RandomStreamTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RandomStreamTest_INCLUDED
#define RandomStreamTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class RandomStreamTest: public CppUnit::TestCase
{
public:
	explicit RandomStreamTest(const std::string& name);
	~RandomStreamTest() override;

	void testStream();
	void testFillFromSystem();
	void testSystemSource();
	void testSystemSourceFails();
	void testDeviceFallback();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // RandomStreamTest_INCLUDED
