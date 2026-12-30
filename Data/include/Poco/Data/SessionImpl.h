//
// SessionImpl.h
//
// Library: Data
// Package: DataCore
// Module:  SessionImpl
//
// Definition of the SessionImpl class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_SessionImpl_INCLUDED
#define Data_SessionImpl_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Format.h"
#include "Poco/SharedPtr.h"
#include "Poco/AutoPtr.h"
#include "Poco/Any.h"


namespace Poco::Data {


class StatementImpl;


class Data_API SessionImpl: public Poco::RefCountedObject
	/// Interface for Session functionality that subclasses must extend.
	/// SessionImpl objects are noncopyable.
{
public:
	using Ptr = Poco::AutoPtr<SessionImpl>;

	static constexpr std::size_t LOGIN_TIMEOUT_INFINITE = 0;
		/// Infinite connection/login timeout.

	static constexpr std::size_t LOGIN_TIMEOUT_DEFAULT = 60;
		/// Default connection/login timeout in seconds.

	static constexpr std::size_t CONNECTION_TIMEOUT_INFINITE = 0;
		/// Infinite connection/login timeout.

	static constexpr std::size_t CONNECTION_TIMEOUT_DEFAULT = CONNECTION_TIMEOUT_INFINITE;
		/// Default connection/login timeout in seconds.

	// ODBC only, otherwise no-op
	static constexpr int CURSOR_USE_ALWAYS = 0;
	static constexpr int CURSOR_USE_IF_NEEDED = 1;
	static constexpr int CURSOR_USE_NEVER = 2;

	explicit SessionImpl(const std::string& connectionString,
		std::size_t loginTimeout = LOGIN_TIMEOUT_DEFAULT);
		/// Creates the SessionImpl.

	~SessionImpl() override;
		/// Destroys the SessionImpl.

	SessionImpl() = delete;
	SessionImpl(const SessionImpl&) = delete;
	SessionImpl& operator = (const SessionImpl&) = delete;

	[[nodiscard]] const std::string& dbmsName() const;
		/// Returns the DBMS name. The name must be set by the
		/// implementation.
		/// Defaults to "unknown".

	[[nodiscard]] virtual Poco::SharedPtr<StatementImpl> createStatementImpl() = 0;
		/// Creates a StatementImpl.

	virtual void open(const std::string& connectionString = "") = 0;
		/// Opens the session using the supplied string.
		/// Can also be used with default empty string to reconnect
		/// a disconnected session.
		/// If the connection is not established within requested timeout
		/// (specified in seconds), a ConnectionFailedException is thrown.
		/// Zero timeout means indefinite

	virtual void close() = 0;
		/// Closes the connection.

	[[nodiscard]] virtual bool isConnected() const = 0;
		/// Returns true if session is connected, false otherwise.

	[[nodiscard]] virtual bool isGood() const;
		/// Returns true if session is good and can be used, false otherwise.
		///
		/// The default implementation returns result of isConnected().

	void setLoginTimeout(std::size_t timeout);
		/// Sets the session login timeout value.

	[[nodiscard]] std::size_t getLoginTimeout() const;
		/// Returns the session login timeout value.

	virtual void setConnectionTimeout(std::size_t timeout) = 0;
		/// Sets the session connection timeout value.

	[[nodiscard]] virtual std::size_t getConnectionTimeout() const = 0;
		/// Returns the session connection timeout value.

	void reconnect();
		/// Closes the connection and opens it again.

	virtual void reset() = 0;
		/// Reset connection with dababase and clears session state, but without disconnecting

	virtual void begin() = 0;
		/// Starts a transaction.

	virtual void commit() = 0;
		/// Commits and ends a transaction.

	virtual void rollback() = 0;
		/// Aborts a transaction.

	[[nodiscard]] virtual bool canTransact() const = 0;
		/// Returns true if session has transaction capabilities.

	[[nodiscard]] virtual bool canAutoBegin() const;
		/// Returns true if Statement may begin a transaction automatically
		/// when autocommit is off and isTransaction() returns false.
		/// The default implementation returns true.

	[[nodiscard]] virtual bool isTransaction() const = 0;
		/// Returns true iff a transaction is in progress, false otherwise.

	virtual void setTransactionIsolation(Poco::UInt32) = 0;
		/// Sets the transaction isolation level.

	[[nodiscard]] virtual Poco::UInt32 getTransactionIsolation() const = 0;
		/// Returns the transaction isolation level.

	virtual bool hasTransactionIsolation(Poco::UInt32) const = 0;
		/// Returns true iff the transaction isolation level corresponding
		/// to the supplied bitmask is supported.

	[[nodiscard]] virtual bool isTransactionIsolation(Poco::UInt32) const = 0;
		/// Returns true iff the transaction isolation level corresponds
		/// to the supplied bitmask.

	[[nodiscard]] virtual const std::string& connectorName() const = 0;
		/// Returns the name of the connector.

	[[nodiscard]] const std::string& connectionString() const;
		/// Returns the connection string.

	[[nodiscard]] static std::string uri(const std::string& connector, const std::string& connectionString);
		/// Returns formatted URI.

	[[nodiscard]] std::string uri() const;
		/// Returns the URI for this session.

	[[nodiscard]] bool isAutocommit() const;
		/// Returns true if autocommit is on, false otherwise.

	[[nodiscard]] bool shouldParse() const;
		/// Returns true if SQL parser is enabled, false otherwise.

	[[nodiscard]] virtual bool hasFeature(const std::string& name) const = 0;
		/// Returns true if session has the named feature.

	virtual void setFeature(const std::string& name, bool state) = 0;
		/// Set the state of a feature.
		///
		/// Features are a generic extension mechanism for session implementations.
		/// and are defined by the underlying SessionImpl instance.
		///
		/// Throws a NotSupportedException if the requested feature is
		/// not supported by the underlying implementation.

	[[nodiscard]] virtual bool getFeature(const std::string& name) const = 0;
		/// Look up the state of a feature.
		///
		/// Features are a generic extension mechanism for session implementations.
		/// and are defined by the underlying SessionImpl instance.
		///
		/// Throws a NotSupportedException if the requested feature is
		/// not supported by the underlying implementation.

	[[nodiscard]] virtual bool hasProperty(const std::string& name) const = 0;
		/// Returns true if session has the named feature.

	virtual void setProperty(const std::string& name, const Poco::Any& value) = 0;
		/// Set the value of a property.
		///
		/// Properties are a generic extension mechanism for session implementations.
		/// and are defined by the underlying SessionImpl instance.
		///
		/// Throws a NotSupportedException if the requested property is
		/// not supported by the underlying implementation.

	[[nodiscard]] virtual Poco::Any getProperty(const std::string& name) const = 0;
		/// Look up the value of a property.
		///
		/// Properties are a generic extension mechanism for session implementations.
		/// and are defined by the underlying SessionImpl instance.
		///
		/// Throws a NotSupportedException if the requested property is
		/// not supported by the underlying implementation.

protected:
	void setDBMSName(const std::string& name);
		/// Sets the DBMS name.

	void setConnectionString(const std::string& connectionString);
		/// Sets the connection string. Should only be called on
		/// disconnected sessions. Throws InvalidAccessException when called on
		/// a connected session.

private:

	std::string _dbmsName;
	std::string _connectionString;
	std::size_t _loginTimeout;
};


//
// inlines
//

inline void SessionImpl::setDBMSName(const std::string& name)
{
	_dbmsName = name;
}


inline const std::string& SessionImpl::dbmsName() const
{
	return _dbmsName;
}


inline const std::string& SessionImpl::connectionString() const
{
	return _connectionString;
}


inline void SessionImpl::setLoginTimeout(std::size_t timeout)
{
	_loginTimeout = timeout;
}


inline std::size_t SessionImpl::getLoginTimeout() const
{
	return _loginTimeout;
}


inline std::string SessionImpl::uri(const std::string& connector,
	const std::string& connectionString)
{
	return format("%s:///%s", connector, connectionString);
}


inline std::string SessionImpl::uri() const
{
	return uri(connectorName(), connectionString());
}


inline bool SessionImpl::canAutoBegin() const
{
	return true;
}


inline bool SessionImpl::isAutocommit() const
{
	return hasFeature("autoCommit") && getFeature("autoCommit");
}


inline bool SessionImpl::shouldParse() const
{
	return hasFeature("sqlParse") && getFeature("sqlParse");
}


} // namespace Poco::Data


#endif // Data_SessionImpl_INCLUDED
