//
// EnvironmentHandle.cpp
//
// Library: Data/ODBC
// Package: ODBC
// Module:  EnvironmentHandle
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/ODBC/EnvironmentHandle.h"
#include "Poco/Data/ODBC/Utility.h"
#include "Poco/Data/ODBC/ODBCException.h"
#include "Poco/Error.h"
#include "Poco/Debugger.h"
#include <cstdint>


namespace Poco::Data::ODBC {


EnvironmentHandle::EnvironmentHandle()
{
	SQLRETURN rc = SQLAllocHandle(SQL_HANDLE_ENV, POCO_ODBC_NULL_HANDLE, &_henv);
	if (Utility::isError(rc))
		throw ODBCException("EnvironmentHandle: Could not initialize ODBC environment.");

	rc = SQLSetEnvAttr(_henv, SQL_ATTR_ODBC_VERSION,
		reinterpret_cast<SQLPOINTER>(static_cast<std::uintptr_t>(SQL_OV_ODBC3)), 0);
	if (Utility::isError(rc))
	{
		EnvironmentError err(_henv);
		throw ODBCException(err.toString());
	}
}


EnvironmentHandle::~EnvironmentHandle()
{
	try
	{
#if defined(_DEBUG)
		SQLRETURN rc = SQLFreeHandle(SQL_HANDLE_ENV, _henv);
		if (Utility::isError(rc))
		{
			EnvironmentError err(_henv);
			Debugger::enter(err.toString(), __FILE__, __LINE__);
		}
#else
		SQLFreeHandle(SQL_HANDLE_ENV, _henv);
#endif
	}
	catch (...)
	{
		poco_unexpected();
	}
}


} // namespace Poco::Data::ODBC
