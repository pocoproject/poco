//
// SharedLibraryTest.h
//
// Definition of the SharedLibraryTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SharedLibraryTest_INCLUDED
#define SharedLibraryTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class SharedLibraryTest: public CppUnit::TestCase
{
public:
	explicit SharedLibraryTest(const std::string& name);
	~SharedLibraryTest() override;

	void testSharedLibrary1();
	void testSharedLibrary2();
	void testSharedLibrary3();
	void testDynamicValuesFromLibrary();
	void testMissingDependencies();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	static std::string getFullName(const std::string& libName);
	static std::string getLibFullName(const std::string& libName);
};


#endif // SharedLibraryTest_INCLUDED
