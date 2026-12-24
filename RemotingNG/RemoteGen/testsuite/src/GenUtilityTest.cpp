//
// GenUtilityTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "GenUtilityTest.h"
#include "GenUtility.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"


GenUtilityTest::GenUtilityTest(const std::string& name): CppUnit::TestCase(name)
{
}


GenUtilityTest::~GenUtilityTest() = default;


void GenUtilityTest::testIsPtrType()
{
	assertTrue (GenUtility::isPtrType("AutoPtr<Item>"));
	assertTrue (GenUtility::isPtrType("Poco::AutoPtr<Item>"));
	assertTrue (GenUtility::isPtrType("SharedPtr<Item>"));
	assertTrue (GenUtility::isPtrType("Poco::SharedPtr<Item>"));
	assertTrue (GenUtility::isPtrType("std::shared_ptr<Item>"));
	assertTrue (GenUtility::isPtrType("std::unique_ptr<Item>"));

	assertTrue (!GenUtility::isPtrType(""));
	assertTrue (!GenUtility::isPtrType("Item"));
	assertTrue (!GenUtility::isPtrType("std::share"));
	assertTrue (!GenUtility::isPtrType("std::vector<std::shared_ptr<Item>>"));
}


void GenUtilityTest::setUp()
{
}


void GenUtilityTest::tearDown()
{
}


CppUnit::Test* GenUtilityTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("GenUtilityTest");

	CppUnit_addTest(pSuite, GenUtilityTest, testIsPtrType);

	return pSuite;
}
