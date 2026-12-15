//
// BSONTestSuite.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BSONTestSuite.h"
#include "DecimalParserTest.h"
#include "DocumentViewTest.h"
#include "ValidatorTest.h"
#include "ValueTest.h"
#include "WriterTest.h"


CppUnit::Test* BSONTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BSONTestSuite");

	pSuite->addTest(ValueTest::suite());
	pSuite->addTest(DecimalParserTest::suite());
	pSuite->addTest(WriterTest::suite());
	pSuite->addTest(DocumentViewTest::suite());
	pSuite->addTest(ValidatorTest::suite());

	return pSuite;
}
