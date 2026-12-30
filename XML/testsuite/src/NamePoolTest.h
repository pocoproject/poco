//
// NamePoolTest.h
//
// Definition of the NamePoolTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NamePoolTest_INCLUDED
#define NamePoolTest_INCLUDED


#include "Poco/XML/XML.h"
#include "CppUnit/TestCase.h"


class NamePoolTest: public CppUnit::TestCase
{
public:
	explicit NamePoolTest(const std::string& name);
	~NamePoolTest() override;

	void testNamePool();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // NamePoolTest_INCLUDED
