//
// ConnectionHandle.cpp
//
// Library: Data/ODBC
// Package: ODBC
// Module:  ConnectionHandle
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/ODBC/ConnectionHandle.h"
#include "Poco/Data/ODBC/Utility.h"
#include "Poco/Data/ODBC/ODBCException.h"


namespace Poco::Data::ODBC {


const std::string ConnectionHandle::UNSUPPORTED_SQLSTATE = "HYC00";
const std::string ConnectionHandle::GEN_ERR_SQLSTATE = "HY000";
const std::string ConnectionHandle::CANT_SET_ATTR_SQLSTATE = "HY011";
const std::string ConnectionHandle::NOT_OPEN_SQLSTATE = "08003";


ConnectionHandle::ConnectionHandle(const std::string& connectString, SQLULEN loginTimeout, SQLULEN timeout):
	_connectString(connectString)
{
	alloc();
	setTimeouts(loginTimeout, timeout);
}


ConnectionHandle::~ConnectionHandle()
{
	try
	{
		disconnect();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void ConnectionHandle::alloc()
{
	if (_pEnvironment != nullptr || _hdbc != nullptr) free();
	_pEnvironment = new EnvironmentHandle;
	if (Utility::isError(SQLAllocHandle(SQL_HANDLE_DBC, _pEnvironment->handle(), &_hdbc)))
	{
		delete _pEnvironment;
		_pEnvironment = nullptr;
		_hdbc = POCO_ODBC_NULL_HDBC;
		throw ODBCException("ODBC: Could not allocate connection handle.");
	}
}


void ConnectionHandle::free()
{
	if (_hdbc != POCO_ODBC_NULL_HDBC)
	{
		SQLFreeHandle(SQL_HANDLE_DBC, _hdbc);
		_hdbc = POCO_ODBC_NULL_HDBC;
	}

	if (_pEnvironment != nullptr)
	{
		delete _pEnvironment;
		_pEnvironment = nullptr;
	}
}


void ConnectionHandle::setTimeouts(SQLULEN loginTimeout, SQLULEN timeout)
{
	if (loginTimeout)
	{
		try
		{
			setLoginTimeout(loginTimeout);
		}
		catch(const NotSupportedException&) {}
	}

	if (timeout)
	{
		try
		{
			setTimeout(static_cast<int>(timeout));
		}
		catch(const NotSupportedException&) {}
	}
}


bool ConnectionHandle::connect(const std::string& connectString, SQLULEN loginTimeout, SQLULEN timeout)
{
	if (isConnected())
		throw Poco::InvalidAccessException("ODBC: connection already established.");

	if (connectString.empty())
		throw Poco::InvalidArgumentException("ODBC: connection string is empty.");

	if (connectString != _connectString)
		_connectString = connectString;

	SQLCHAR connectOutput[512] = {0};
	SQLSMALLINT result;

	if (_pEnvironment == nullptr) alloc();
	else if (_connected) static_cast<void>(closeConnection()); // the connection died, or SQLDisconnect was called on the handle

	setTimeouts(loginTimeout, timeout);

	if (*this && Utility::isError(Poco::Data::ODBC::SQLDriverConnect(_hdbc
		, nullptr
		,const_cast<SQLCHAR*>(reinterpret_cast<const SQLCHAR*>(_connectString.c_str()))
		,static_cast<SQLSMALLINT>(SQL_NTS)
		, connectOutput
		, sizeof(connectOutput)
		, &result
		, SQL_DRIVER_NOPROMPT)))
	{
		ConnectionError err(_hdbc);
		disconnect();
		throw ConnectionFailedException(err.toString());
	}
	_connected = (_hdbc != POCO_ODBC_NULL_HDBC);

	try
	{
		// Setting timeouts before connection is valid by standard (as it makes sense for login timeout),
		// but not all drivers comply, so we have to check and try again after successful connection.
		// Furthermore, it appears that Oracle has only one timeout, so it is not possible to have
		// different login and connection timeouts. Last but not least, some ODBC drivers (eg. DataDirect
		// for Oracle) flat out refuse to set login timeout and return error - that's why these calls
		// are wrapped in try/catch and silently ignore errors.
		if (static_cast<SQLULEN>(getTimeout()) != timeout)
			setTimeout(static_cast<int>(timeout));
		if (static_cast<SQLULEN>(getLoginTimeout()) != loginTimeout)
			setLoginTimeout(loginTimeout);
	}
	catch(NotSupportedException&){}
	catch(InvalidAccessException&){}

	return _hdbc != POCO_ODBC_NULL_HDBC;
}


bool ConnectionHandle::disconnect()
{
	bool disconnected = true;
	if (_connected)
	{
		// a dead connection must be disconnected too, or neither handle can be freed
		SQLRETURN rc = closeConnection();
		disconnected = !Utility::isError(rc) || isNotOpen(ConnectionError(_hdbc));
	}

	free();
	return disconnected;
}


SQLRETURN ConnectionHandle::closeConnection()
{
	// SQLDisconnect frees the statement and descriptor handles of the connection
	++*_pGeneration;
	_connected = false;

	// SQLDisconnect fails while a transaction is open; the result of the
	// rollback does not matter, SQLDisconnect reports whether the connection is closed
	SQLEndTran(SQL_HANDLE_DBC, _hdbc, SQL_ROLLBACK);
	return SQLDisconnect(_hdbc);
}


void ConnectionHandle::setTimeoutImpl(SQLULEN timeout, SQLINTEGER attribute)
{
	if (attribute != SQL_ATTR_LOGIN_TIMEOUT && attribute != SQL_ATTR_CONNECTION_TIMEOUT)
		throw InvalidArgumentException(Poco::format("ODBC::ConnectionHandle::setTimeoutImpl(%d)", attribute));

	if (attribute == SQL_ATTR_CONNECTION_TIMEOUT && !isConnected()) // can't set this on not connected session
		return;

	if (*this && Utility::isError(SQLSetConnectAttr(_hdbc, attribute, reinterpret_cast<SQLPOINTER>(timeout), 0)))
	{
		ConnectionError e(_hdbc);
		std::string name;
		switch (attribute)
		{
			case SQL_ATTR_LOGIN_TIMEOUT:
				name = "LOGIN"s;
				break;
			case SQL_ATTR_CONNECTION_TIMEOUT:
				name = "CONNECTION"s;
				break;
			default:
				break;
		}

		if (isUnsupported(e))
			throw NotSupportedException(Poco::format("ConnectionHandle::setTimeoutImpl(%s)", name));
		else if (isGenError(e) || cantSetAttr(e))
			throw InvalidAccessException(Poco::format("ConnectionHandle::setTimeoutImpl(%s)", name));

		throw ConnectionFailedException(e.toString());
	}
}


int ConnectionHandle::getTimeoutImpl(SQLINTEGER attribute) const
{
	SQLUINTEGER timeout = 0;
	if (_hdbc != nullptr && Utility::isError(SQLGetConnectAttr(_hdbc, attribute, &timeout, sizeof(timeout), nullptr)))
	{
		ConnectionError e(_hdbc);
		if (isUnsupported(e))
			throw NotSupportedException("ConnectionHandle::getTimeoutImpl(%s)");

		throw ConnectionFailedException(e.toString());
	}
	return static_cast<int>(timeout);
}


bool ConnectionHandle::isUnsupported(const ConnectionError& e) const
{
	const ConnectionDiagnostics& cd = e.diagnostics();
	int diagRecs = cd.count();
	for (int i = 0; i < diagRecs; ++i)
	{
		if (cd.sqlState(i) == UNSUPPORTED_SQLSTATE)
		{
			return true;
		}
	}
	return false;
}


bool ConnectionHandle::isGenError(const ConnectionError& e) const
{
	const ConnectionDiagnostics& cd = e.diagnostics();
	int diagRecs = cd.count();
	for (int i = 0; i < diagRecs; ++i)
	{
		if (cd.sqlState(i) == GEN_ERR_SQLSTATE)
		{
			return true;
		}
	}
	return false;
}


bool ConnectionHandle::cantSetAttr(const ConnectionError& e) const
{
	const ConnectionDiagnostics& cd = e.diagnostics();
	int diagRecs = cd.count();
	for (int i = 0; i < diagRecs; ++i)
	{
		if (cd.sqlState(i) == CANT_SET_ATTR_SQLSTATE)
		{
			return true;
		}
	}
	return false;
}


bool ConnectionHandle::isNotOpen(const ConnectionError& e) const
{
	const ConnectionDiagnostics& cd = e.diagnostics();
	int diagRecs = cd.count();
	for (int i = 0; i < diagRecs; ++i)
	{
		if (cd.sqlState(i) == NOT_OPEN_SQLSTATE)
		{
			return true;
		}
	}
	return false;
}


bool ConnectionHandle::isConnected() const
{
	if (_hdbc == nullptr) return false;

	SQLINTEGER value = -1;

	if (Utility::isError(Poco::Data::ODBC::SQLGetConnectAttr(_hdbc,
		SQL_ATTR_CONNECTION_DEAD,
		&value,
		sizeof(value),
		nullptr))) return false;

	return (SQL_CD_FALSE == value);
}


} // namespace Poco::Data::ODBC
