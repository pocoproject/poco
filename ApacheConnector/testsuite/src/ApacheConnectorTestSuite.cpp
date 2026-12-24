//
// ApacheConnectorTestSuite.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ApacheConnectorTestSuite.h"
#include "ApacheConnectorTest.h"


CppUnit::Test* ApacheConnectorTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ApacheConnectorTestSuite");

	pSuite->addTest(ApacheConnectorTest::suite());

	return pSuite;
}
