//
// QuotedPrintableTest.h
//
// Definition of the QuotedPrintableTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef QuotedPrintableTest_INCLUDED
#define QuotedPrintableTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class QuotedPrintableTest: public CppUnit::TestCase
{
public:
	explicit QuotedPrintableTest(const std::string& name);
	~QuotedPrintableTest() override;

	void testEncode();
	void testDecode();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // QuotedPrintableTest_INCLUDED
