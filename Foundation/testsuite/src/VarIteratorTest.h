//
// VarIteratorTest.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarIteratorTest
//
// Definition of the VarIteratorTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarIteratorTest_INCLUDED
#define VarIteratorTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class VarIteratorTest: public CppUnit::TestCase
{
public:
	VarIteratorTest() = delete;
	explicit VarIteratorTest(const std::string& name);
	~VarIteratorTest() override;

	void testIteratorHeaderAlone();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // VarIteratorTest_INCLUDED
