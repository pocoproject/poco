//
// HashingTestSuite.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HashingTestSuite.h"
#include "LinearHashTableTest.h"
#include "HashSetTest.h"
#include "HashMapTest.h"


CppUnit::Test* HashingTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HashingTestSuite");

	pSuite->addTest(LinearHashTableTest::suite());
	pSuite->addTest(HashSetTest::suite());
	pSuite->addTest(HashMapTest::suite());

	return pSuite;
}
