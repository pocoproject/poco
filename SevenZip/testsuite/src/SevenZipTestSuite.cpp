//
// SevenZipTestSuite.cpp
//
// Library: SevenZip
// Package: SevenZip
// Module:  SevenZipTestSuite
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SevenZipTestSuite.h"
#include "ArchiveTest.h"


CppUnit::Test* SevenZipTestSuite::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SevenZipTestSuite");

	pSuite->addTest(ArchiveTest::suite());

	return pSuite;
}
