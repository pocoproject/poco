//
// BSONTestSuite.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BSONTestSuite.h"
#include "ValueTest.h"


CppUnit::Test* BSONTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BSONTestSuite");

	pSuite->addTest(ValueTest::suite());

	return pSuite;
}
