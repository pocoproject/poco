//
// DigestStreamTest.h
//
// Definition of the DigestStreamTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DigestStreamTest_INCLUDED
#define DigestStreamTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class DigestStreamTest: public CppUnit::TestCase
{
public:
	explicit DigestStreamTest(const std::string& name);
	~DigestStreamTest() override;

	void testInputStream();
	void testOutputStream1();
	void testOutputStream2();
	void testToFromHex();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // DigestStreamTest_INCLUDED
