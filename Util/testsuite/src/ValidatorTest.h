//
// ValidatorTest.h
//
// Definition of the ValidatorTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ValidatorTest_INCLUDED
#define ValidatorTest_INCLUDED


#include "Poco/Util/Util.h"
#include "CppUnit/TestCase.h"


class ValidatorTest: public CppUnit::TestCase
{
public:
	explicit ValidatorTest(const std::string& name);
	~ValidatorTest() override;

	void testRegExpValidator();
	void testIntValidator();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ValidatorTest_INCLUDED
