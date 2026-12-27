//
// CounterTest.h
//
// Definition of the CounterTest class.
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CounterTest_INCLUDED
#define CounterTest_INCLUDED


#include "CppUnit/TestCase.h"


class CounterTest: public CppUnit::TestCase
{
public:
	explicit CounterTest(const std::string& name);
	~CounterTest() override = default;

	void testBasicBehavior();
	void testInvalidName();
	void testLabels();
	void testForEach();
	void testConcurrency();
	void testExport();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // CounterTest_INCLUDED
