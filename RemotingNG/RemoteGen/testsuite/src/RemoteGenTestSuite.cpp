//
// RemoteGenTestSuite.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RemoteGenTestSuite.h"
#include "GenUtilityTest.h"


CppUnit::Test* RemoteGenTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RemoteGenTestSuite");

	pSuite->addTest(GenUtilityTest::suite());

	return pSuite;
}
