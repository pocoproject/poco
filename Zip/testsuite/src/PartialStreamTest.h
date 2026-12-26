//
// PartialStreamTest.h
//
// Definition of the PartialStreamTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PartialStreamTest_INCLUDED
#define PartialStreamTest_INCLUDED


#include "Poco/Zip/Zip.h"
#include "CppUnit/TestCase.h"


class PartialStreamTest: public CppUnit::TestCase
{
public:
	explicit PartialStreamTest(const std::string& name);
	~PartialStreamTest() override;

	void testReading();
	void testWriting();
	void testWritingZero();
	void testWritingOne();
	void testAutoDetect();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // PartialStreamTest_INCLUDED
