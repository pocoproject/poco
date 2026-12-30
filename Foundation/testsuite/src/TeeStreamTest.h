//
// TeeStreamTest.h
//
// Definition of the TeeStreamTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TeeStreamTest_INCLUDED
#define TeeStreamTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class TeeStreamTest: public CppUnit::TestCase
{
public:
	explicit TeeStreamTest(const std::string& name);
	~TeeStreamTest() override;

	void testTeeInputStream();
	void testTeeOutputStream();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // TeeStreamTest_INCLUDED
