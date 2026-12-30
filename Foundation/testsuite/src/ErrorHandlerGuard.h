//
// ErrorHandlerGuard.h
//
// Definition of the ErrorHandlerGuard class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ErrorHandlerGuard_INCLUDED
#define ErrorHandlerGuard_INCLUDED


#include "Poco/ErrorHandler.h"
#include "Poco/Bugcheck.h"


class ErrorHandlerGuard
	/// Installs an ErrorHandler for the time of a test.
{
public:
	POCO_NODISCARD_CTOR explicit ErrorHandlerGuard(Poco::ErrorHandler& handler);
		/// Installs the handler and keeps the previous one.

	~ErrorHandlerGuard();
		/// Installs the previous handler again.

	ErrorHandlerGuard() = delete;
	ErrorHandlerGuard(const ErrorHandlerGuard&) = delete;
	ErrorHandlerGuard(ErrorHandlerGuard&&) = delete;
	ErrorHandlerGuard& operator = (const ErrorHandlerGuard&) = delete;
	ErrorHandlerGuard& operator = (ErrorHandlerGuard&&) = delete;

private:
	Poco::ErrorHandler* _pPrevious;
};


//
// inlines
//
inline ErrorHandlerGuard::ErrorHandlerGuard(Poco::ErrorHandler& handler):
	_pPrevious(Poco::ErrorHandler::set(&handler))
{
}


inline ErrorHandlerGuard::~ErrorHandlerGuard()
{
	try
	{
		Poco::ErrorHandler::set(_pPrevious);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


#endif // ErrorHandlerGuard_INCLUDED
