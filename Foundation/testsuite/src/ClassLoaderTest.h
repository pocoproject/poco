//
// ClassLoaderTest.h
//
// Definition of the ClassLoaderTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ClassLoaderTest_INCLUDED
#define ClassLoaderTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ClassLoaderTest: public CppUnit::TestCase
{
public:
	explicit ClassLoaderTest(const std::string& name);
	~ClassLoaderTest() override;

	void testClassLoader1();
	void testClassLoader2();
	void testClassLoader3();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	static std::string getFullName(const std::string& libName);
};


#endif // ClassLoaderTest_INCLUDED
