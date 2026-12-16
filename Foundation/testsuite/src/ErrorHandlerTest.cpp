//
// ErrorHandlerTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ErrorHandlerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "CountingErrorHandler.h"
#include "ErrorHandlerGuard.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Exception.h"
#include <exception>
#include <stdexcept>


using Poco::ErrorHandler;


ErrorHandlerTest::ErrorHandlerTest(const std::string& name): CppUnit::TestCase(name)
{
}


void ErrorHandlerTest::testHandleExceptionPtr()
{
	CountingErrorHandler errorHandler;
	ErrorHandlerGuard errorHandlerGuard(errorHandler);

	ErrorHandler::handle(std::make_exception_ptr(Poco::NotFoundException("key")));
	assertEqual (1, errorHandler.pocoExceptions());
	assertEqual (0, errorHandler.stdExceptions());
	assertEqual (0, errorHandler.otherExceptions());

	ErrorHandler::handle(std::make_exception_ptr(std::runtime_error("failure")));
	assertEqual (1, errorHandler.pocoExceptions());
	assertEqual (1, errorHandler.stdExceptions());
	assertEqual (0, errorHandler.otherExceptions());

	ErrorHandler::handle(std::make_exception_ptr(42));
	assertEqual (1, errorHandler.pocoExceptions());
	assertEqual (1, errorHandler.stdExceptions());
	assertEqual (1, errorHandler.otherExceptions());
}


void ErrorHandlerTest::setUp()
{
}


void ErrorHandlerTest::tearDown()
{
}


CppUnit::Test* ErrorHandlerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ErrorHandlerTest");

	CppUnit_addTest(pSuite, ErrorHandlerTest, testHandleExceptionPtr);

	return pSuite;
}
