//
// NDCTest.h
//
// Definition of the NDCTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NDCTest_INCLUDED
#define NDCTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class NDCTest: public CppUnit::TestCase
{
public:
	explicit NDCTest(const std::string& name);
	~NDCTest() override;

	void testNDC();
	void testNDCScope();
	void testNDCMultiThread();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void runInThread();
};


#endif // NDCTest_INCLUDED
