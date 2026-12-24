//
// UniqueExpireLRUCacheTest.h
//
// Tests for UniqueExpireLRUCache
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef UniqueExpireLRUCacheTest_INCLUDED
#define UniqueExpireLRUCacheTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class UniqueExpireLRUCacheTest: public CppUnit::TestCase
{
public:
	explicit UniqueExpireLRUCacheTest(const std::string& name);
	~UniqueExpireLRUCacheTest() override;

	void testClear();
	void testAccessClear();
	void testExpire0();
	void testExpireN();
	void testCacheSize0();
	void testCacheSize1();
	void testCacheSize2();
	void testCacheSizeN();
	void testDuplicateAdd();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();
};


#endif // UniqueExpireLRUCacheTest_INCLUDED
