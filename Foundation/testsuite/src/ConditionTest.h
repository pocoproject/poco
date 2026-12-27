//
// ConditionTest.h
//
// Definition of the ConditionTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ConditionTest_INCLUDED
#define ConditionTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ConditionTest: public CppUnit::TestCase
{
public:
	explicit ConditionTest(const std::string& name);
	~ConditionTest() override;

	void testSignal();
	void testBroadcast();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ConditionTest_INCLUDED
