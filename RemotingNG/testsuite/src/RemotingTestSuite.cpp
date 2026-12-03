//
// RemotingTestSuite.cpp
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RemotingTestSuite.h"
#include "RemotingTest.h"
#include "EventFilterTest.h"
#include "EventDispatcherTest.h"
#include "URIUtilityTest.h"
#include "MethodHandlerTest.h"


CppUnit::Test* RemotingTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RemotingTestSuite");

	pSuite->addTest(RemotingTest::suite());
	pSuite->addTest(EventFilterTest::suite());
	pSuite->addTest(EventDispatcherTest::suite());
	pSuite->addTest(URIUtilityTest::suite());
	pSuite->addTest(MethodHandlerTest::suite());

	return pSuite;
}
