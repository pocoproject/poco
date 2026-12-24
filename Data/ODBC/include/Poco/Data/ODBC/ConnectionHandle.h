//
// ConnectionHandle.h
//
// Library: Data/ODBC
// Package: ODBC
// Module:  ConnectionHandle
//
// Definition of ConnectionHandle.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_ODBC_ConnectionHandle_INCLUDED
#define Data_ODBC_ConnectionHandle_INCLUDED


#include "Poco/Data/ODBC/ODBC.h"
#include "Poco/Data/ODBC/EnvironmentHandle.h"
#include "Poco/Data/ODBC/Error.h"
#ifdef POCO_OS_FAMILY_WINDOWS
#include "Poco/UnWindows.h"
#endif
#include <sqltypes.h>
#include <atomic>
#include <memory>


namespace Poco::Data::ODBC {

class SessionImpl;

class ODBC_API ConnectionHandle
	/// ODBC connection handle class
{
public:
	using Counter = std::atomic<Poco::UInt32>;
		/// The type of the counter that generation() returns.

	static const std::string UNSUPPORTED_SQLSTATE;
	static const std::string GEN_ERR_SQLSTATE;
	static const std::string CANT_SET_ATTR_SQLSTATE;
	static const std::string NOT_OPEN_SQLSTATE;

	explicit ConnectionHandle(const std::string& connectString = "", SQLULEN loginTimeout = 0, SQLULEN timeout = 0);
		/// Creates the ConnectionHandle.
		///
		/// NOTE: some drivers/DBMS do not distinguish between login and connection timeouts,
		/// and setting one timeout overwrites the other.

	ConnectionHandle(const ConnectionHandle&) = delete;
	const ConnectionHandle& operator=(const ConnectionHandle&) = delete;

	~ConnectionHandle();
		/// Creates the ConnectionHandle.

	bool connect(const std::string& connectString = "", SQLULEN loginTimeout = 0, SQLULEN timeout = 0);
		/// Connects the handle to the database.
		/// A previous connection that is no longer alive is disconnected first.

	bool disconnect();
		/// Disconnects the handle from database.
		/// Rolls back an open transaction first, and disconnects
		/// a connection that is no longer alive too.

	[[nodiscard]] bool isConnected() const;
		/// Returns true if connected.

	[[nodiscard]] std::shared_ptr<const Counter> generation() const;
		/// Returns the number of connections the handle has closed.
		/// SQLDisconnect frees the statement and descriptor handles
		/// allocated on a connection, so such a handle must not be
		/// used or freed once the number has changed.

	void setTimeout(int timeout);
		/// Sets the connection timeout in seconds.

	[[nodiscard]] int getTimeout() const;
		/// Returns the connection timeout in seconds.

	void setLoginTimeout(SQLULEN timeout);
		/// Sets the login timeout in seconds.
		/// Must be called before the connection attempt.

	[[nodiscard]] int getLoginTimeout() const;
		/// Returns the login timeout in seconds.
		/// Must be called before the connection attempt.

	[[nodiscard]] const SQLHDBC& handle() const;
		/// Returns const reference to handle;

	[[nodiscard]] const SQLHDBC* pHandle() const;
		/// Returns const pointer to handle;

	[[nodiscard]] operator const SQLHDBC& () const;
		/// Const conversion operator into reference to native type.

	[[nodiscard]] explicit operator bool();
		/// Returns true if handles are not null.
		/// True value is not a guarantee that the connection is valid.

private:
	[[nodiscard]] operator SQLHDBC& ();
		/// Conversion operator into reference to native type.

	[[nodiscard]] SQLHDBC& handle();
		/// Returns reference to handle;

	void alloc();
		/// Allocates the connection handle.

	void free();
		/// Frees the connection handle.

	void setTimeoutImpl(SQLULEN timeout, SQLINTEGER attribute);
		/// Sets the timeout for the attribute.

	[[nodiscard]] int getTimeoutImpl(SQLINTEGER attribute) const;
		/// Returns the timeout for the attribute.

	void setTimeouts(SQLULEN loginTimeout, SQLULEN timeout);

	[[nodiscard]] bool isUnsupported(const ConnectionError& e) const;
		/// Returns true if SQLSTATE is "HYC000"
		/// (Optional feature not implemented)

	[[nodiscard]] bool isGenError(const ConnectionError& e) const;
		/// Returns true if SQLSTATE is "HY000"
		/// (General error)

	[[nodiscard]] bool cantSetAttr(const ConnectionError& e) const;
		/// Returns true if SQLSTATE is "HY011"
		/// (Can't set attribute)

	[[nodiscard]] bool isNotOpen(const ConnectionError& e) const;
		/// Returns true if SQLSTATE is "08003"
		/// (Connection not open)

	[[nodiscard]] SQLRETURN closeConnection();
		/// Rolls back an open transaction and disconnects,
		/// but does not free the handle.

	const EnvironmentHandle* _pEnvironment = nullptr;
	SQLHDBC                  _hdbc = POCO_ODBC_NULL_HDBC;
	std::string              _connectString;
	bool                     _connected = false;
	std::shared_ptr<Counter> _pGeneration = std::make_shared<Counter>(0);

	friend class Poco::Data::ODBC::SessionImpl;
};


using Connection = ConnectionHandle;


//
// inlines
//
inline ConnectionHandle::operator const SQLHDBC& () const
{
	return handle();
}


inline ConnectionHandle::operator bool()
{
	return _pEnvironment != nullptr && _hdbc != POCO_ODBC_NULL_HDBC;
}


inline const SQLHDBC& ConnectionHandle::handle() const
{
	return _hdbc;
}


inline const SQLHDBC* ConnectionHandle::pHandle() const
{
	return &_hdbc;
}


inline std::shared_ptr<const ConnectionHandle::Counter> ConnectionHandle::generation() const
{
	return _pGeneration;
}


inline ConnectionHandle::operator SQLHDBC& ()
{
	return handle();
}


inline SQLHDBC& ConnectionHandle::handle()
{
	return _hdbc;
}


inline void ConnectionHandle::setTimeout(int timeout)
{
	setTimeoutImpl(static_cast<SQLULEN>(timeout), SQL_ATTR_CONNECTION_TIMEOUT);
}


inline int ConnectionHandle::getTimeout() const
{
	return getTimeoutImpl(SQL_ATTR_CONNECTION_TIMEOUT);
}


inline void ConnectionHandle::setLoginTimeout(SQLULEN timeout)
{
	setTimeoutImpl(timeout, SQL_ATTR_LOGIN_TIMEOUT);
}


inline int ConnectionHandle::getLoginTimeout() const
{
	return getTimeoutImpl(SQL_ATTR_LOGIN_TIMEOUT);
}


} // namespace Poco::Data::ODBC


#endif
