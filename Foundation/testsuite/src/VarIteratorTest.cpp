//
// VarIteratorTest.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarIteratorTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "VarIteratorTest.h"
#include "VarIteratorOnly.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Dynamic/Var.h"
#include <vector>


using Poco::Dynamic::Var;


VarIteratorTest::VarIteratorTest(const std::string& name): CppUnit::TestCase(name)
{
}


VarIteratorTest::~VarIteratorTest() = default;


void VarIteratorTest::testIteratorHeaderAlone()
{
	// sumByIterator() is compiled with Poco/Dynamic/VarIterator.h as its only Poco header.
	const Var var = std::vector<Var>{1, 2, 3};
	assertEqual (6, sumByIterator(var));
}


void VarIteratorTest::setUp()
{
}


void VarIteratorTest::tearDown()
{
}


CppUnit::Test* VarIteratorTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("VarIteratorTest");

	CppUnit_addTest(pSuite, VarIteratorTest, testIteratorHeaderAlone);

	return pSuite;
}
