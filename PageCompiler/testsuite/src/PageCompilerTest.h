//
// PageCompilerTest.h
//
// Definition of the PageCompilerTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PageCompilerTest_INCLUDED
#define PageCompilerTest_INCLUDED


#include "CppUnit/TestCase.h"


class PageCompilerTest: public CppUnit::TestCase
{
public:
	explicit PageCompilerTest(const std::string& name);
	~PageCompilerTest() override;

	void testHandler();
	void testHandlerNoForm();
	void testStringify();
	void testStringifyNoForm();
	void testStringifyEscape();
	void testHandleRequest();
	void testHandleRequestNoForm();
	void testHandleRequestEscape();
	void testHandleRequestBuffered();
	void testHandleRequestCompressed();
	void testOverrideDeclarations();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // PageCompilerTest_INCLUDED
