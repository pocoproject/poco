//
// ExpireCacheTest.h
//
// Tests for ExpireCache
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef ExpireCacheTest_INCLUDED
#define ExpireCacheTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ExpireCacheTest: public CppUnit::TestCase
{
public:
	explicit ExpireCacheTest(const std::string& name);
	~ExpireCacheTest() override;

	void testClear();
	void testDuplicateAdd();
	void testExpire0();
	void testExpireN();
	void testAccessExpireN();
	void testExpireWithHas();
	void testAccessExpireGet();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();
};


#endif // ExpireCacheTest_INCLUDED
