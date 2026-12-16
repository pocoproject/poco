//
// ErrorHandlerTest.h
//
// Definition of the ErrorHandlerTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ErrorHandlerTest_INCLUDED
#define ErrorHandlerTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ErrorHandlerTest: public CppUnit::TestCase
{
public:
	ErrorHandlerTest() = delete;

	explicit ErrorHandlerTest(const std::string& name);
	~ErrorHandlerTest() override = default;

	void testHandleExceptionPtr();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // ErrorHandlerTest_INCLUDED
