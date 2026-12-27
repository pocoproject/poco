//
// MemoryPoolTest.h
//
// Definition of the MemoryPoolTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MemoryPoolTest_INCLUDED
#define MemoryPoolTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class MemoryPoolTest: public CppUnit::TestCase
{
public:
	explicit MemoryPoolTest(const std::string& name);
	~MemoryPoolTest() override;

	void testMemoryPool();
	void testFastMemoryPool();
	void testMemoryPoolObserversDuringGetAndRelease();
	void testFastMemoryPoolObserversDuringGetAndRelease();
	void memoryPoolBenchmark();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MemoryPoolTest_INCLUDED
