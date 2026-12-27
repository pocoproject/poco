//
// SessionImpl.h
//
// Library: Data/MySQL
// Package: MySQL
// Module:  SessionImpl
//
// Definition of the SessionImpl class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_MySQL_SessionImpl_INCLUDED
#define Data_MySQL_SessionImpl_INCLUDED


#include "Poco/Data/MySQL/MySQL.h"
#include "Poco/Data/AbstractSessionImpl.h"
#include "Poco/Data/MySQL/SessionHandle.h"
#include "Poco/Data/MySQL/StatementExecutor.h"
#include "Poco/Data/MySQL/ResultMetadata.h"
#include "Poco/SharedPtr.h"
#include "Poco/Mutex.h"
#include <algorithm>


namespace Poco::Data::MySQL {


class MySQL_API SessionImpl: public Poco::Data::AbstractSessionImpl<SessionImpl>
	/// Implements SessionImpl interface
{
public:
	static const std::string MYSQL_READ_UNCOMMITTED;
	static const std::string MYSQL_READ_COMMITTED;
	static const std::string MYSQL_REPEATABLE_READ;
	static const std::string MYSQL_SERIALIZABLE;

	explicit SessionImpl(const std::string& connectionString, std::size_t loginTimeout = LOGIN_TIMEOUT_DEFAULT);
		/// Creates the SessionImpl. Opens a connection to the database.
		///
		/// Connection string format:
		///     <str> == <assignment> | <assignment> ';' <str>
		///     <assignment> == <name> '=' <value>
		///     <name> == 'host' | 'port' | 'user' | 'password' | 'db' | 'compress' | 'auto-reconnect' | 'reset' | 'fail-readonly'
		///     <value> == [~;]*
		///
		/// The following settings are supported:
		///   - host: MySQL server hostname or IP address (default: localhost)
		///   - port: MySQL server port number (default: 3306)
		///   - user: MySQL user name
		///   - password: MySQL password
		///   - compress: enable compression (true/false; default: false)
		///   - auto-reconnect: enable automatic reconnect (true/false; default: false)
		///   - secure-auth: use secure authentication (true/false; default: false)
		///   - character-set: connection character set (default: utf8)
		///   - reset: reset connection when returned to SessionPool by calling
		///     mysql_reset_connection().
		///   - fail-readonly: if set to true, the session will fail
		///     if the database becomes read-only. This corresponds to
		///     setFailIfInnoReadOnly(true).
		///
		/// Warning: Due to a bug in MySQL, resetting the connection with mysql_reset_connection()
		/// could change the character encoding used for the connection. Therefore the
		/// reset option should be used with caution.

	~SessionImpl() override;
		/// Destroys the SessionImpl.

	[[nodiscard]] Poco::SharedPtr<Poco::Data::StatementImpl> createStatementImpl() override;
		/// Returns an MySQL StatementImpl

	void open(const std::string& connection = "") override;
		/// Opens a connection to the database.
		/// Throws InvalidAccessException if the session is already connected.

	void close() override;
		/// Closes the connection.
		/// The session is not in a transaction afterwards; the server rolls an open one back.

	void reset() override;
		/// Reset connection with dababase and clears session state, but without disconnecting

	[[nodiscard]] bool isConnected() const override;
		/// Returns true if connected, false otherwise.

	[[nodiscard]] bool isGood() const override;
		/// Returns true iff the database session is good.
		/// For the session to be considered good:
		///   - it must be connected
		///   - and it's last error code must be 0,
		///     or mysql_ping() must be okay.
		///
		/// Furthermore, if the "failIfInnoReadOnly" property
		/// has been set to true, the innodb_read_only setting
		/// must be false. The flag is only checked if the
		/// session has a non-zero error code.

	void setConnectionTimeout(std::size_t timeout) override;
		/// Sets the session connection timeout value.
		/// Throws NullPointerException if the session is not connected.

	[[nodiscard]] std::size_t getConnectionTimeout() const override;
		/// Returns the session connection timeout value.

	void begin() override;
		/// Starts a transaction
		/// Throws NullPointerException if the session is not connected.

	void commit() override;
		/// Commits and ends a transaction
		/// Throws NullPointerException if the session is not connected.

	void rollback() override;
		/// Aborts a transaction
		/// Throws NullPointerException if the session is not connected.
		/// If the rollback fails because the connection is lost, the transaction counts as ended.

	[[nodiscard]] bool canTransact() const override;
		/// Returns true if session has transaction capabilities.

	[[nodiscard]] bool isTransaction() const override;
		/// Returns true iff a transaction is a transaction is in progress, false otherwise.

	void setTransactionIsolation(Poco::UInt32 ti) override;
		/// Sets the transaction isolation level.
		/// Throws NullPointerException if the session is not connected.

	[[nodiscard]] Poco::UInt32 getTransactionIsolation() const override;
		/// Returns the transaction isolation level.
		/// Throws NullPointerException if the session is not connected.

	[[nodiscard]] bool hasTransactionIsolation(Poco::UInt32 ti) const override;
		/// Returns true iff the transaction isolation level corresponding
		/// to the supplied bitmask is supported.

	[[nodiscard]] bool isTransactionIsolation(Poco::UInt32 ti) const override;
		/// Returns true iff the transaction isolation level corresponds
		/// to the supplied bitmask.
		/// Throws NullPointerException if the session is not connected.

	void autoCommit(const std::string&, bool val);
		/// Sets autocommit property for the session.
		/// If the session is not connected, only records the value; open() turns autocommit on.

	[[nodiscard]] bool isAutoCommit(const std::string& name="") const;
		/// Returns autocommit property value.

	void setInsertId(const std::string&, const Poco::Any&);
		/// Try to set insert id - do nothing.

	[[nodiscard]] Poco::Any getInsertId(const std::string&) const;
		/// Get insert id
		/// Throws NullPointerException if the session is not connected.

	void setFailIfInnoReadOnly(const std::string&, bool value);
		/// Sets the "failIfInnoReadOnly" feature. If set, isGood() will
		/// return false if the database is in read-only mode.

	[[nodiscard]] bool getFailIfInnoReadOnly(const std::string&) const;
		/// Returns the state of the "failIfInnoReadOnly" feature.

	void setLastError(int err);
		/// Sets an error code. If a non-zero error code is set, the session
		/// is considered bad.

	[[nodiscard]] int getLastError() const;
		/// Returns the last set error code.

	[[nodiscard]] SessionHandle& handle();
		// Get handle

	[[nodiscard]] const std::string& connectorName() const override;
		/// Returns the name of the connector.

private:
	template <typename T>
	[[nodiscard]] static inline T& getValue(MYSQL_BIND* pResult, T& val)
	{
		return val = *static_cast<T*>(pResult->buffer);
	}

	template <typename T>
	[[nodiscard]] T& getSetting(const std::string& name, T& val) const
		/// Returns required setting.
		/// Limited to one setting at a time.
	{
		StatementExecutor ex(_handle);
		ResultMetadata metadata;
		metadata.reset();
		ex.prepare(Poco::format("SELECT @@%s", name));
		metadata.init(ex.handle());

		if (metadata.columnsReturned() > 0)
			ex.bindResult(metadata.row());
		else
			throw InvalidArgumentException("No data returned.");

		ex.execute();
		if (!ex.fetch())
			throw InvalidArgumentException("No data returned.");
		MYSQL_BIND* pResult = metadata.row();
		return getValue<T>(pResult, val);
	}

	void setName();

	std::string           _connector;
	mutable SessionHandle _handle;
	bool                  _reset = false;
	bool                  _connected = false;
	bool                  _inTransaction = false;
	bool                  _failIfInnoReadOnly = false;
	std::size_t           _timeout = CONNECTION_TIMEOUT_DEFAULT;
	mutable int           _lastError = 0;
	Poco::FastMutex       _mutex;
};


//
// inlines
//
inline bool SessionImpl::canTransact() const
{
	return true;
}


inline void SessionImpl::setInsertId(const std::string&, const Poco::Any&)
{
}


inline Poco::Any SessionImpl::getInsertId(const std::string&) const
{
	return Poco::Any(static_cast<Poco::UInt64>(mysql_insert_id(_handle.handle())));
}


inline void SessionImpl::setFailIfInnoReadOnly(const std::string&, bool value)
{
	_failIfInnoReadOnly = value;
}


inline bool SessionImpl::getFailIfInnoReadOnly(const std::string&) const
{
	return _failIfInnoReadOnly;
}


inline void SessionImpl::setLastError(int err)
{
	_lastError = err;
}


inline int SessionImpl::getLastError() const
{
	return _lastError;
}


inline SessionHandle& SessionImpl::handle()
{
	return _handle;
}


inline const std::string& SessionImpl::connectorName() const
{
	return _connector;
}


inline bool SessionImpl::isTransaction() const
{
	return _inTransaction;
}


inline bool SessionImpl::isTransactionIsolation(Poco::UInt32 ti) const
{
	return getTransactionIsolation() == ti;
}


inline std::size_t SessionImpl::getConnectionTimeout() const
{
	return _timeout;
}


template <>
inline std::string& SessionImpl::getValue(MYSQL_BIND* pResult, std::string& val)
{
	val.assign(static_cast<char*>(pResult->buffer), std::min(*pResult->length, pResult->buffer_length));
	return val;
}


} // namespace Poco::Data::MySQL


#endif // Data_MySQL_SessionImpl_INCLUDED
